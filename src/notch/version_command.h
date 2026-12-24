#ifndef NOTCH_VERSION_COMMAND_H_
#define NOTCH_VERSION_COMMAND_H_

#include <filesystem>
#include <functional>
#include <ostream>
#include <string>
#include <string_view>

#include "notch/project.h"

namespace notch {

// The Changelog's file name, in the Project root.
constexpr std::string_view kChangelogFileName = "CHANGELOG.md";

// Makes content the whole content of file, or throws std::system_error, whose
// code().message() is the reason, and leaves file as it was. notch uses
// writeFileAtomically; tests can pass a fake that throws.
using FileWriter = std::function<void(const std::filesystem::path &file, std::string_view content)>;

// Today's date in the local time zone, as YYYY-MM-DD. Throws
// std::runtime_error when the local time can't be read.
std::string localDate();

// What `notch version` was asked to do.
struct VersionOptions {
    bool dry_run = false;  // print what would happen and change nothing
    bool release = false;  // also commit and tag
};

// Runs `notch version` for a loaded Project: works out the next Version from
// the commits since the Version tag, then writes it to project.file and its
// section to the Changelog in project.root. With options.release, also commits
// those two files and puts the new Version tag on that commit; without it,
// never commits or tags.
//
// date is the section's date, as YYYY-MM-DD. Results go to out and problems
// to err, each problem as "notch: <message>". <hash7> is the first 7
// characters of a hash, and v<new> is versionTag of the new Version. In order,
// stopping at the first failure:
//
//  1. Checks with git that project.root is in a repository with commits. A
//     GitError in this step or steps 2, 3 and 5 is printed; returns kExitGit.
//  2. With release, prints the first of these that applies and returns
//     kExitReleaseRefused:
//     - in a shallow clone, "notch: cannot release: this is a shallow clone;
//       fetch the full history and tags first";
//     - on a detached HEAD, "notch: cannot release: HEAD is not on a branch";
//     - when a tracked file anywhere in the repository has staged or unstaged
//       changes, "notch: cannot release: tracked files have uncommitted
//       changes".
//  3. Reads the commits. With dry_run, prints "notch: skipping <hash7>: not a
//     Conventional Commit: <first line>" to err for each commit that doesn't
//     parse. Without it, such commits are skipped silently.
//  4. When no commit asks for a Bump, prints "notch: no releasable commits
//     since v<Version>", or "... since the first commit" when there is no
//     Version tag, to err and returns kExitNothingToRelease.
//  5. With release, when refs/tags/v<new> exists, whatever it points at,
//     prints "notch: cannot release: tag v<new> already exists" and returns
//     kExitReleaseRefused.
//  6. Prints "<old> -> <new>" to out. With dry_run, also prints a blank line
//     and the Changelog section, then with release the lines "would commit
//     chore(release): v<new>" and "would tag v<new>", and returns kExitOk
//     without opening the Changelog or calling write_file.
//  7. Reads both files and builds both new contents, then calls write_file for
//     the Changelog first and project.file second. A missing Changelog is
//     created. When a file can't be read or written, prints "notch: cannot
//     write <path>: <reason>" and returns kExitWrite. If the Changelog was
//     written by then, that line is followed by "notch: <path> was already
//     written" without release; with release, the Changelog is restored
//     instead. When the Project file no longer holds a Version, prints the
//     diagnostics and returns kExitProject; nothing is written then.
//  8. Without release, returns kExitOk. With release, commits exactly the two
//     files, each at its writeTarget, with releaseCommitMessage as message, and
//     prints "committed <hash7> chore(release): v<new>" to out. When that
//     fails, prints the GitError's output() unchanged, ended with a newline
//     when it isn't empty and has none, then "notch: <what()>", restores both
//     files and their index entries, and returns kExitGit.
//  9. Puts the annotated tag v<new>, with message v<new>, on that commit,
//     prints "tagged v<new>" to out and returns kExitOk. When that fails,
//     prints the GitError as in step 8, then "notch: v<new> is committed but
//     not tagged; finish with: git tag -a v<new> -m v<new> <full hash>", and
//     returns kExitGit. The commit and both files stay.
//
// Restoring gives a file that was written its exact earlier content back
// through write_file, and removes a Changelog that didn't exist; when the
// Changelog is a symlink, the file it leads to is removed and the link stays.
// Only step 8 touches the index, and a file outside the repository has no
// index entry to put back. Everything is attempted, even after a failure. Each
// content or index entry that can't be restored prints "notch: cannot restore
// <path>: <reason>" to err, and the exit code stays that of the original
// failure.
//
// The exit codes are in cli.h.
int runVersion(const Project &project, const VersionOptions &options, std::string_view date,
               const FileWriter &write_file, std::ostream &out, std::ostream &err);

}  // namespace notch

#endif  // NOTCH_VERSION_COMMAND_H_
