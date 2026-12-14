#ifndef NOTCH_CLI_H_
#define NOTCH_CLI_H_

#include <ostream>
#include <span>
#include <string_view>

namespace notch {

// Exit code for a successful run.
constexpr int kExitOk = 0;

// Exit code for a command line notch does not understand.
constexpr int kExitUsage = 2;

// Exit code for any Project file problem, including no Project file found.
constexpr int kExitProject = 3;

// Runs the notch command line.
//
// args holds the arguments without the program name. Normal output goes to
// out and diagnostics to err. A subcommand that needs the Project loads the
// file named by --file, or finds one by Discovery from
// std::filesystem::current_path(). Returns the process exit code: kExitOk on
// success, kExitUsage for a command line notch does not understand, and
// kExitProject when the Project file is missing, unreadable or invalid.
int run(std::span<const std::string_view> args, std::ostream &out, std::ostream &err);

}  // namespace notch

#endif  // NOTCH_CLI_H_
