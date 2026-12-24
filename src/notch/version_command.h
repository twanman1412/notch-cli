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

// Runs `notch version` for a loaded Project: works out the next Version from
// the commits since the Version tag, then writes it to project.file and its
// section to the Changelog in project.root. Never commits or tags.
//
// date is the section's date, as YYYY-MM-DD. Results go to out and problems
// to err, each problem as "notch: <message>". In order, stopping at the first
// failure:
//
// 1. Reads the history with git. A GitError is printed; returns kExitGit.
// 2. With dry_run, prints "notch: skipping <hash7>: not a Conventional
//    Commit: <first line>" to err for each commit that doesn't parse. Without
//    it, such commits are skipped silently.
// 3. When no commit asks for a Bump, prints "notch: no releasable commits
//    since v<Version>", or "... since the first commit" when there is no
//    Version tag, to err and returns kExitNothingToRelease.
// 4. Prints "<old> -> <new>" to out. With dry_run, also prints a blank line
//    and the Changelog section, and returns kExitOk without opening the
//    Changelog or calling write_file.
// 5. Reads both files and builds both new contents, then calls write_file for
//    the Changelog first and project.file second. When a file can't be read
//    or written, prints "notch: cannot write <path>: <reason>", followed by
//    "notch: <path> was already written" when the Changelog was, and returns
//    kExitWrite. A missing Changelog is created. When the Project file no
//    longer holds a Version, prints the diagnostics and returns kExitProject;
//    nothing is written then.
//
// Returns kExitOk when both files are written. The exit codes are in cli.h.
int runVersion(const Project &project, bool dry_run, std::string_view date, const FileWriter &write_file,
               std::ostream &out, std::ostream &err);

}  // namespace notch

#endif  // NOTCH_VERSION_COMMAND_H_
