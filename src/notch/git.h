#ifndef NOTCH_GIT_H_
#define NOTCH_GIT_H_

#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace notch {

// One commit, as git stores it.
struct Commit {
    std::string hash;     // full hash: 40 lowercase hexadecimal characters
    std::string message;  // full message in UTF-8: first line, body and footers, with any final newline
};

// Thrown by every function in this header when git is missing, the Project
// root or the repository is unfit, or a git command fails. what() is the
// message for the user, without the "notch: " prefix and without a newline.
//
// Each function below lists the messages of its own. All but findGit also
// throw "git <subcommand> failed: <reason>" when git can't be started or
// fails in any other way. The reason is the first line git wrote to stderr,
// "exit code <n>" when it wrote none, or why git couldn't be started. For the
// "git add", "git commit" and "git tag" of commitFiles and createTag, the
// reason is always "exit code <n>" when git ran, and output() holds the rest.
class GitError : public std::runtime_error {
public:
    // message becomes what(), and output what output() returns.
    explicit GitError(const std::string &message, std::string output = {});

    // Everything git wrote to stderr, hook output included, byte for byte, for
    // commitFiles and createTag when git ran and failed. Empty otherwise, and
    // when git wrote nothing.
    const std::string &output() const;

private:
    std::string output_;
};

// In every function below, git is what findGit returned and root is the
// Project root, an absolute path. git runs in root. None of them changes the
// repository, except the last three: commitFiles, restoreIndexEntry and
// createTag.

// The absolute path of the git program on the PATH. Throws GitError
// "git not found on PATH" when there is none.
std::filesystem::path findGit();

// Checks that root is in a git work tree, which may start at a parent folder.
// Throws GitError "<root> is not in a git repository" when it is not, also
// for a bare repository or a folder inside .git. When git can't read the
// repository although root or a parent holds .git, throws
// "git rev-parse failed: <reason>" instead.
void requireWorkTree(const std::filesystem::path &git, const std::filesystem::path &root);

// Checks that HEAD resolves to a commit. root must be in a work tree. Throws
// GitError "the repository has no commits" when it does not.
void requireCommits(const std::filesystem::path &git, const std::filesystem::path &root);

// Whether refs/tags/<tag> exists and names a commit, directly or through an
// annotated tag. tag is a tag name without refs/tags/, such as "v1.2.0". A
// branch called tag doesn't count, nor does a tag on anything but a commit.
bool tagNamesCommit(const std::filesystem::path &git, const std::filesystem::path &root, std::string_view tag);

// The commits reachable from HEAD that change a path under root, newest
// first, in git log's order. since is a tag name without refs/tags/, for
// which tagNamesCommit is true: commits reachable from it are left out. With
// std::nullopt every commit reachable from HEAD counts. Commits on merged
// branches are included even when the other side already had their changes.
// Empty when no commit qualifies. HEAD must resolve to a commit.
std::vector<Commit> commitsSince(const std::filesystem::path &git, const std::filesystem::path &root,
                                 const std::optional<std::string> &since);

// Whether the repository is a shallow clone, which lacks part of the history.
// root must be in a work tree.
bool isShallowClone(const std::filesystem::path &git, const std::filesystem::path &root);

// Whether HEAD is on a branch, not detached. root must be in a work tree.
bool headIsOnBranch(const std::filesystem::path &git, const std::filesystem::path &root);

// Whether a tracked file anywhere in the repository, also outside root, has
// staged or unstaged changes, a deleted file included. Untracked files don't
// count. The answer is what git status reports, so files marked
// assume-unchanged or skip-worktree stay hidden, and submodules follow the
// user's configuration. root must be in a work tree.
bool hasUncommittedChanges(const std::filesystem::path &git, const std::filesystem::path &root);

// Whether refs/tags/<tag> exists, whatever it points at, unlike
// tagNamesCommit. tag is a tag name without refs/tags/, such as "v1.2.0". A
// branch called tag doesn't count.
bool tagExists(const std::filesystem::path &git, const std::filesystem::path &root, std::string_view tag);

// Stages files, then commits exactly those with message, following the user's
// hooks and signing. Returns the new commit's full hash.
//
// files are paths as writeTarget returns them, and are taken literally, not as
// patterns. They may be untracked. Changes to other files, staged ones
// included, stay out of the commit.
//
// Throws GitError "git add failed: exit code <n>", as for an ignored file or
// one outside the repository, or "git commit failed: exit code <n>", as when a
// hook rejects the commit. Both carry output(). Some or all of files may be
// staged then; restoreIndexEntry undoes that.
std::string commitFiles(const std::filesystem::path &git, const std::filesystem::path &root,
                        std::span<const std::filesystem::path> files, std::string_view message);

// Puts file's index entry back to HEAD, removing it when HEAD has none. file
// is a path as writeTarget returns it, taken literally, and may not exist. The
// work tree is left alone. Does nothing for a file outside the work tree. HEAD
// must resolve to a commit.
void restoreIndexEntry(const std::filesystem::path &git, const std::filesystem::path &root,
                       const std::filesystem::path &file);

// Creates the annotated tag on commit, a full hash, with message, following
// the user's signing configuration. tag is a tag name without refs/tags/.
// Throws GitError "git tag failed: exit code <n>", with output(), also when
// the tag exists; no tag is created or changed then.
void createTag(const std::filesystem::path &git, const std::filesystem::path &root, std::string_view tag,
               std::string_view message, std::string_view commit);

}  // namespace notch

#endif  // NOTCH_GIT_H_
