#ifndef NOTCH_CLI_H_
#define NOTCH_CLI_H_

#include <ostream>
#include <span>
#include <string_view>

namespace notch {

// Exit code for a successful run.
constexpr int kExitOk = 0;

// Exit code for `run` when a Step fails or cannot be started.
constexpr int kExitTargetFailed = 1;

// Exit code for a command line notch does not understand, a Target name the
// Project lacks, or a Target argument the Shell can't pass on.
constexpr int kExitUsage = 2;

// Exit code for any Project file problem, including no Project file found.
constexpr int kExitProject = 3;

// Exit code for `version` when no commit since the Version tag asks for a
// Bump. Nothing was written.
constexpr int kExitNothingToRelease = 4;

// Exit code for `version` when git is missing, the Project is not in a
// repository, the repository has no commits, or a git command failed, also
// when `version --release` can't commit or tag.
constexpr int kExitGit = 5;

// Exit code for `version` when notch.toml or CHANGELOG.md could not be
// written, or the local date could not be read.
constexpr int kExitWrite = 6;

// Exit code for `version --release` when a release check failed: a shallow
// clone, a detached HEAD, uncommitted changes to tracked files, or a tag for
// the new Version that already exists. Nothing was written.
constexpr int kExitReleaseRefused = 7;

// Exit code for `run` when a Step was ended by an interrupt (128 + SIGINT).
constexpr int kExitInterrupted = 130;

// Runs the notch command line.
//
// args holds the arguments without the program name. Normal output goes to
// out and diagnostics to err. A subcommand that needs the Project loads the
// file named by --file, or finds one by Discovery from
// std::filesystem::current_path(). Returns the process exit code: kExitOk on
// success, kExitUsage for a command line notch does not understand, a Target
// name the Project lacks or a Target argument the Shell can't pass on, and
// kExitProject when the Project file is missing, unreadable or invalid. The
// run subcommand runs Targets and their Dependencies, passing the arguments
// after the first `--` to the last Step of the one Target named before it. It
// writes its echo and failure lines to err, and returns
// kExitTargetFailed when a Step fails or cannot be started, and
// kExitInterrupted when a Step was ended by an interrupt. The version
// subcommand works out the next Version and writes it with its Changelog
// section, and with --release also commits and tags them. It returns
// kExitNothingToRelease, kExitGit, kExitWrite or kExitReleaseRefused when it
// cannot.
int run(std::span<const std::string_view> args, std::ostream &out, std::ostream &err);

}  // namespace notch

#endif  // NOTCH_CLI_H_
