#include "notch/git.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "notch/process.h"

namespace notch {
namespace {

// The first line of text, without its line ending.
std::string firstLine(std::string_view text) {
    return std::string(text.substr(0, text.find_first_of("\r\n")));
}

GitError commandFailed(const std::string &subcommand, const std::string &reason) {
    return GitError("git " + subcommand + " failed: " + reason);
}

// The error for a git that ran and exited non-zero.
GitError commandFailed(const std::string &subcommand, const CapturedResult &result) {
    const std::string line = firstLine(result.err);
    return commandFailed(subcommand, line.empty() ? "exit code " + std::to_string(result.exit_code) : line);
}

// The error for a git that ran and exited non-zero while changing the
// repository. Hooks may have written to stderr too, so all of it is kept.
GitError changeFailed(const std::string &subcommand, const CapturedResult &result) {
    return GitError("git " + subcommand + " failed: exit code " + std::to_string(result.exit_code), result.err);
}

// Runs git in root; args starts with the subcommand, and global_options go
// before it. Throws GitError only when git can't be started: the caller checks
// the exit code.
CapturedResult runGit(const std::filesystem::path &git, const std::filesystem::path &root,
                      const std::vector<std::string> &args, const std::vector<std::string> &global_options = {}) {
    std::vector<std::string> command_line = global_options;
    command_line.insert(command_line.end(), args.begin(), args.end());

    try {
        return runCaptured(git, command_line, root);
    } catch (const StepStartError &error) {
        throw commandFailed(args.front(), error.what());
    }
}

// Runs a git command that answers a question with its exit code: 0 for yes, 1
// for no. Throws GitError on any other.
bool askGit(const std::filesystem::path &git, const std::filesystem::path &root, const std::vector<std::string> &args) {
    const CapturedResult result = runGit(git, root, args);
    if (result.exit_code == 0) return true;
    if (result.exit_code == 1) return false;

    throw commandFailed(args.front(), result);
}

// Whether revision names a commit, directly or through an annotated tag.
bool resolvesToCommit(const std::filesystem::path &git, const std::filesystem::path &root, const std::string &revision) {
    return askGit(git, root, {"rev-parse", "--verify", "--quiet", revision + "^{commit}"});
}

// Whether folder or one of its parents holds .git, a folder or a file.
// Symlinks are resolved first, since git searches from the real folder.
bool isUnderGitEntry(const std::filesystem::path &folder) {
    std::error_code error;
    std::filesystem::path current = std::filesystem::canonical(folder, error);
    if (error) return false;

    while (true) {
        if (std::filesystem::exists(current / ".git", error)) return true;
        if (current == current.parent_path()) return false;

        current = current.parent_path();
    }
}

// text without its final newline. Unlike firstLine, it keeps a newline inside a path.
std::string withoutFinalNewline(std::string text) {
    if (text.ends_with('\n')) {
        text.pop_back();
    }

    return text;
}

// The pathspec that matches only path, in UTF-8 and with forward slashes.
// Without ":(literal)", a file name such as "[x]*" would be a pattern. The
// option --literal-pathspecs does the same, but git passes it on to hooks,
// where it would break their own patterns.
std::string literalPathspec(const std::filesystem::path &path) {
    const std::u8string utf8 = path.generic_u8string();
    return ":(literal)" + std::string(utf8.begin(), utf8.end());
}

// The work tree's top folder, with symlinks resolved.
std::filesystem::path workTreeTop(const std::filesystem::path &git, const std::filesystem::path &root) {
    const CapturedResult result = runGit(git, root, {"rev-parse", "--show-toplevel"});
    if (result.exit_code != 0) throw commandFailed("rev-parse", result);

    const std::string top = withoutFinalNewline(result.out);
    std::error_code error;
    std::filesystem::path canonical = std::filesystem::canonical(std::u8string(top.begin(), top.end()), error);
    if (error) throw commandFailed("rev-parse", top + ": " + error.message());

    return canonical;
}

// Whether file is somewhere in folder. Both are absolute, without symlinks.
bool isInside(const std::filesystem::path &file, const std::filesystem::path &folder) {
    const std::filesystem::path relative = file.lexically_relative(folder);
    return !relative.empty() && *relative.begin() != "..";
}

// Splits "<hash> NUL <message> NUL", repeated.
std::vector<Commit> parseLog(std::string_view output) {
    std::vector<Commit> commits;
    std::size_t position = 0;
    const auto next_field = [&] {
        const std::string_view field = output.substr(position, output.find('\0', position) - position);
        position = std::min(position + field.size() + 1, output.size());
        return std::string(field);
    };

    while (position < output.size()) {
        std::string hash = next_field();
        std::string message = next_field();
        commits.push_back(Commit{std::move(hash), std::move(message)});
    }

    return commits;
}

}  // namespace

GitError::GitError(const std::string &message, std::string output)
    : std::runtime_error(message), output_(std::move(output)) {
}

const std::string &GitError::output() const {
    return output_;
}

std::filesystem::path findGit() {
    const std::optional<std::filesystem::path> git = findOnPath("git");
    if (!git) throw GitError("git not found on PATH");

    return *git;
}

void requireWorkTree(const std::filesystem::path &git, const std::filesystem::path &root) {
    const CapturedResult result = runGit(git, root, {"rev-parse", "--is-inside-work-tree"});
    if (result.exit_code == 0 && firstLine(result.out) == "true") return;
    if (result.exit_code != 0 && isUnderGitEntry(root)) throw commandFailed("rev-parse", result);

    throw GitError(root.string() + " is not in a git repository");
}

void requireCommits(const std::filesystem::path &git, const std::filesystem::path &root) {
    if (!resolvesToCommit(git, root, "HEAD")) throw GitError("the repository has no commits");
}

bool tagNamesCommit(const std::filesystem::path &git, const std::filesystem::path &root, std::string_view tag) {
    return resolvesToCommit(git, root, "refs/tags/" + std::string(tag));
}

std::vector<Commit> commitsSince(const std::filesystem::path &git, const std::filesystem::path &root,
                                 const std::optional<std::string> &since) {
    const std::string range = since ? "refs/tags/" + *since + "..HEAD" : "HEAD";

    // The --no options and the encoding override the user's configuration,
    // which could change the commits listed or add text to the output.
    const CapturedResult result = runGit(git, root,
                                         {"log", "-z", "--full-history", "--no-follow", "--no-show-signature",
                                          "--encoding=UTF-8", "--format=%H%x00%B", range, "--", "."});
    if (result.exit_code != 0) throw commandFailed("log", result);

    return parseLog(result.out);
}

bool isShallowClone(const std::filesystem::path &git, const std::filesystem::path &root) {
    const CapturedResult result = runGit(git, root, {"rev-parse", "--is-shallow-repository"});
    if (result.exit_code != 0) throw commandFailed("rev-parse", result);

    return firstLine(result.out) == "true";
}

bool headIsOnBranch(const std::filesystem::path &git, const std::filesystem::path &root) {
    return askGit(git, root, {"symbolic-ref", "--quiet", "HEAD"});
}

bool hasUncommittedChanges(const std::filesystem::path &git, const std::filesystem::path &root) {
    // Without optional locks, git status doesn't write a refreshed index.
    const CapturedResult result = runGit(git, root, {"status", "--porcelain", "-z", "--untracked-files=no"},
                                         {"--no-optional-locks"});
    if (result.exit_code != 0) throw commandFailed("status", result);

    return !result.out.empty();
}

bool tagExists(const std::filesystem::path &git, const std::filesystem::path &root, std::string_view tag) {
    return askGit(git, root, {"show-ref", "--verify", "--quiet", "refs/tags/" + std::string(tag)});
}

std::string commitFiles(const std::filesystem::path &git, const std::filesystem::path &root,
                        std::span<const std::filesystem::path> files, std::string_view message) {
    std::vector<std::string> add = {"add", "--"};
    std::vector<std::string> commit = {"commit", "--quiet", "-m", std::string(message), "--"};
    for (const std::filesystem::path &file : files) {
        add.push_back(literalPathspec(file));
        commit.push_back(literalPathspec(file));
    }

    // git commit refuses untracked files, so they are staged first.
    const CapturedResult added = runGit(git, root, add);
    if (added.exit_code != 0) throw changeFailed("add", added);

    const CapturedResult committed = runGit(git, root, commit);
    if (committed.exit_code != 0) throw changeFailed("commit", committed);

    const CapturedResult head = runGit(git, root, {"rev-parse", "HEAD"});
    if (head.exit_code != 0) throw commandFailed("rev-parse", head);

    return firstLine(head.out);
}

void restoreIndexEntry(const std::filesystem::path &git, const std::filesystem::path &root,
                       const std::filesystem::path &file) {
    // git reset fails for a file outside the work tree.
    if (!isInside(file, workTreeTop(git, root))) return;

    const CapturedResult result = runGit(git, root, {"reset", "--quiet", "--", literalPathspec(file)});
    if (result.exit_code != 0) throw commandFailed("reset", result);
}

void createTag(const std::filesystem::path &git, const std::filesystem::path &root, std::string_view tag,
               std::string_view message, std::string_view commit) {
    const CapturedResult result = runGit(git, root,
                                         {"tag", "-a", std::string(tag), "-m", std::string(message), std::string(commit)});
    if (result.exit_code != 0) throw changeFailed("tag", result);
}

}  // namespace notch
