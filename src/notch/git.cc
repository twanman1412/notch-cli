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

std::string commitFiles(const std::filesystem::path &, const std::filesystem::path &,
                        std::span<const std::filesystem::path>, std::string_view) {
    throw GitError("commitFiles is not implemented");
}

void restoreIndexEntry(const std::filesystem::path &, const std::filesystem::path &,
                       const std::filesystem::path &) {
    throw GitError("restoreIndexEntry is not implemented");
}

void createTag(const std::filesystem::path &, const std::filesystem::path &, std::string_view,
               std::string_view, std::string_view) {
    throw GitError("createTag is not implemented");
}

}  // namespace notch
