#ifndef NOTCH_GIT_H_
#define NOTCH_GIT_H_

#include <filesystem>
#include <optional>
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
// "exit code <n>" when it wrote none, or why git couldn't be started.
class GitError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// In every function below, git is what findGit returned and root is the
// Project root, an absolute path. git runs in root. None of them changes the
// repository.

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

}  // namespace notch

#endif  // NOTCH_GIT_H_
