#include "notch/target_arguments.h"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

#include "notch/process.h"

namespace notch {
namespace {

// The characters an argument may hold and still need no quotes. Spelled out,
// so that neither the locale nor a byte of a UTF-8 character matters.
constexpr std::string_view kShBareCharacters =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-./:=,@%+";
constexpr std::string_view kCmdBareCharacters =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-./:@+\\";

// The whitespace that makes a Step blank.
constexpr std::string_view kWhitespace = " \t\n\r\v\f";

std::string_view withoutTrailingWhitespace(std::string_view text) {
    // npos + 1 is 0, so text that is only whitespace becomes empty.
    return text.substr(0, text.find_last_not_of(kWhitespace) + 1);
}

bool staysBare(std::string_view argument, std::string_view bare_characters) {
    return !argument.empty() && argument.find_first_not_of(bare_characters) == std::string_view::npos;
}

std::string quoteForSh(std::string_view argument) {
    if (staysBare(argument, kShBareCharacters)) return std::string(argument);

    std::string quoted = "'";
    for (const char c : argument) {
        if (c == '\'') {
            quoted += R"('\'')";
        } else {
            quoted += c;
        }
    }
    quoted += '\'';

    return quoted;
}

std::string quoteForCmd(std::string_view argument) {
    if (staysBare(argument, kCmdBareCharacters)) return std::string(argument);

    // The program that gets the argument reads \" as a quote that doesn't
    // close, so the backslashes before the closing quote are doubled.
    const std::size_t trailing_backslashes = argument.size() - (argument.find_last_not_of('\\') + 1);

    std::string quoted = "\"";
    quoted += argument;
    quoted.append(trailing_backslashes, '\\');
    quoted += '"';

    return quoted;
}

}  // namespace

bool canPassArgument(ShellKind kind, std::string_view argument) {
    if (kind == ShellKind::kSh) return true;

    return argument.find_first_of("\"%\r\n") == std::string_view::npos;
}

std::string appendArguments(ShellKind kind, std::string_view step, std::span<const std::string> args) {
    if (args.empty()) return std::string(step);

    std::string text(withoutTrailingWhitespace(step));
    for (const std::string &argument : args) {
        text += ' ';
        text += kind == ShellKind::kSh ? quoteForSh(argument) : quoteForCmd(argument);
    }

    return text;
}

}  // namespace notch
