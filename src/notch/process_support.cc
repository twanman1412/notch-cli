#include "notch/process_support.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <iterator>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "notch/process.h"

namespace notch {
namespace {

char lowerAscii(char c) {
    if (c >= 'A' && c <= 'Z') return static_cast<char>(c - 'A' + 'a');

    return c;
}

bool sameName(std::string_view a, std::string_view b, bool ignore_case) {
    if (!ignore_case) return a == b;

    return std::ranges::equal(a, b, [](char x, char y) { return lowerAscii(x) == lowerAscii(y); });
}

// The name of a "NAME=value" entry, or empty when the entry has none.
std::string_view entryName(std::string_view entry) {
    const std::size_t equals = entry.find('=');
    if (equals == std::string_view::npos || equals == 0) return {};

    return entry.substr(0, equals);
}

std::string utf8(const std::filesystem::path &path) {
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

// argument, quoted by the CommandLineToArgvW rules.
std::string quoteArgument(std::string_view argument) {
    std::string quoted = "\"";
    std::size_t backslashes = 0;

    for (const char c : argument) {
        if (c == '\\') {
            ++backslashes;
            continue;
        }

        if (c == '"') {
            quoted.append(2 * backslashes + 1, '\\');
        } else {
            quoted.append(backslashes, '\\');
        }
        backslashes = 0;
        quoted += c;
    }

    quoted.append(2 * backslashes, '\\');
    quoted += '"';
    return quoted;
}

}  // namespace

std::vector<std::string> mergeEnvironment(std::span<const std::string> base,
                                          const std::map<std::string, std::string> &env,
                                          bool ignore_case) {
    std::vector<std::string> merged;
    std::vector<bool> placed(env.size(), false);

    for (const std::string &entry : base) {
        const std::string_view name = entryName(entry);
        const auto override = name.empty()
                                      ? env.end()
                                      : std::ranges::find_if(env, [&](const auto &item) { return sameName(item.first, name, ignore_case); });

        if (override == env.end()) {
            merged.push_back(entry);
            continue;
        }

        const auto index = static_cast<std::size_t>(std::distance(env.begin(), override));
        if (placed[index]) continue;

        merged.push_back(override->first + "=" + override->second);
        placed[index] = true;
    }

    std::size_t index = 0;
    for (const auto &[name, value] : env) {
        if (!placed[index]) {
            merged.push_back(name + "=" + value);
        }
        ++index;
    }

    return merged;
}

std::string windowsCommandLine(const Shell &shell, std::string_view step) {
    const std::string program = "\"" + utf8(shell.program) + "\"";

    if (shell.kind == ShellKind::kCmd) return program + " /d /s /c \"" + std::string(step) + "\"";

    return program + " -c " + quoteArgument(step);
}

std::string windowsCommandLine(const std::filesystem::path &program, std::span<const std::string> args) {
    std::string command_line = "\"" + utf8(program) + "\"";
    for (const std::string &arg : args) {
        command_line += " " + quoteArgument(arg);
    }

    return command_line;
}

}  // namespace notch
