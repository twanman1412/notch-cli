#ifndef NOTCH_PROCESS_SUPPORT_H_
#define NOTCH_PROCESS_SUPPORT_H_

// Internal to notch_core: platform-neutral helpers that both process
// implementations use, so they can be tested on every platform.

#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "notch/process.h"

namespace notch {

// env laid over base: an override replaces the base entry with the same
// name, compared ignoring ASCII case when ignore_case is true (Windows),
// and keeps the override's spelling. Entries are "NAME=value".
std::vector<std::string> mergeEnvironment(std::span<const std::string> base,
                                          const std::map<std::string, std::string> &env,
                                          bool ignore_case);

// The UTF-8 command line CreateProcessW gets for step:
// kSh:  "<program>" -c <step quoted by the CommandLineToArgvW rules>
// kCmd: "<program>" /d /s /c "<step>"
std::string windowsCommandLine(const Shell &shell, std::string_view step);

// The UTF-8 command line CreateProcessW gets to run program with args:
// "<program>", then a space and the argument for each of args, always in
// double quotes and escaped by the CommandLineToArgvW rules, so the program
// gets every argument back unchanged, the empty one included.
std::string windowsCommandLine(const std::filesystem::path &program, std::span<const std::string> args);

}  // namespace notch

#endif  // NOTCH_PROCESS_SUPPORT_H_
