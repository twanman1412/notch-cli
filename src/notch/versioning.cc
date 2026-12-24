#include "notch/versioning.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace notch {
namespace {

constexpr std::string_view kWhitespace = " \t\r\n\v\f";

// The character checks are ASCII-only, unlike <cctype>, which follows the locale.
bool isLetter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool isFooterTokenCharacter(char c) {
    return isLetter(c) || (c >= '0' && c <= '9') || c == '-';
}

std::string toLowercase(std::string_view letters) {
    std::string lowercase(letters);
    for (char &c : lowercase) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }

    return lowercase;
}

std::string_view trim(std::string_view text) {
    const std::size_t first = text.find_first_not_of(kWhitespace);
    if (first == std::string_view::npos) return {};

    return text.substr(first, text.find_last_not_of(kWhitespace) - first + 1);
}

// Removes prefix from the front of text. Returns false, leaving text as it
// is, when text doesn't start with it.
bool consume(std::string_view &text, std::string_view prefix) {
    if (!text.starts_with(prefix)) return false;

    text.remove_prefix(prefix.size());
    return true;
}

// Removes the first line, with its newline, from text and returns it without
// the newline.
std::string_view takeLine(std::string_view &text) {
    const std::string_view line = text.substr(0, text.find('\n'));
    text.remove_prefix(std::min(line.size() + 1, text.size()));

    return line;
}

// Parses a message's first line. The result has no hash and no breaking note.
std::optional<ConventionalCommit> parseHeader(std::string_view line) {
    const auto type_end = std::find_if_not(line.begin(), line.end(), isLetter);
    const std::string_view type = line.substr(0, static_cast<std::size_t>(type_end - line.begin()));
    if (type.empty()) return std::nullopt;

    line.remove_prefix(type.size());

    std::string_view scope;
    if (consume(line, "(")) {
        scope = line.substr(0, line.find_first_of("()"));
        line.remove_prefix(scope.size());
        if (scope.empty() || !consume(line, ")")) return std::nullopt;
    }

    const bool breaking = consume(line, "!");
    if (!consume(line, ": ")) return std::nullopt;

    const std::string_view subject = trim(line);
    if (subject.empty()) return std::nullopt;

    return ConventionalCommit{"", toLowercase(type), std::string(scope), std::string(subject), breaking, ""};
}

bool isFooterLine(std::string_view line) {
    if (!consume(line, "BREAKING CHANGE")) {
        const auto token_end = std::find_if_not(line.begin(), line.end(), isFooterTokenCharacter);
        if (token_end == line.begin()) return false;

        line.remove_prefix(static_cast<std::size_t>(token_end - line.begin()));
    }

    return line.starts_with(": ") || line.starts_with(" #");
}

// Appends text to note, after one space when both hold something.
void appendToNote(std::string &note, std::string_view text) {
    if (text.empty()) return;

    if (!note.empty()) {
        note += ' ';
    }
    note += text;
}

// Reads the breaking-change footers in body, the message after its first
// line, into commit.
void parseBreakingFooters(std::string_view body, ConventionalCommit &commit) {
    bool after_blank_line = false;
    bool in_note = false;
    while (!body.empty()) {
        std::string_view line = takeLine(body);
        if (trim(line).empty()) {
            after_blank_line = true;
            in_note = false;
            continue;
        }
        if (!after_blank_line) continue;

        if (isFooterLine(line)) {
            in_note = consume(line, "BREAKING CHANGE: ") || consume(line, "BREAKING-CHANGE: ");
            commit.breaking = commit.breaking || in_note;
        }
        if (in_note) {
            appendToNote(commit.breaking_note, trim(line));
        }
    }
}

// The numbers of a SemVer string, as decimal strings so that any length works.
struct VersionNumbers {
    std::string major;
    std::string minor;
    std::string patch;
};

// Splits "X.Y.Z", without prerelease or build metadata.
VersionNumbers splitNumbers(std::string_view core) {
    const std::size_t first_dot = core.find('.');
    const std::size_t second_dot = core.find('.', first_dot + 1);

    return {
            std::string(core.substr(0, first_dot)),
            std::string(core.substr(first_dot + 1, second_dot - first_dot - 1)),
            std::string(core.substr(second_dot + 1)),
    };
}

// Adds one to a decimal number.
std::string increment(std::string number) {
    const std::size_t last_non_nine = number.find_last_not_of('9');
    if (last_non_nine == std::string::npos) return "1" + std::string(number.size(), '0');

    ++number[last_non_nine];
    std::fill(number.begin() + static_cast<std::ptrdiff_t>(last_non_nine) + 1, number.end(), '0');
    return number;
}

// The level a prerelease of these numbers already stands for.
Bump prereleaseLevel(const VersionNumbers &numbers) {
    if (numbers.patch != "0") return Bump::kPatch;
    if (numbers.minor != "0") return Bump::kMinor;

    return Bump::kMajor;
}

}  // namespace

std::optional<ConventionalCommit> parseConventionalCommit(const Commit &commit) {
    std::string_view rest = commit.message;
    std::optional<ConventionalCommit> parsed = parseHeader(takeLine(rest));
    if (!parsed) return std::nullopt;

    parsed->hash = commit.hash;
    parseBreakingFooters(rest, *parsed);

    return parsed;
}

Bump bumpFor(const ConventionalCommit &commit) {
    if (commit.breaking) return Bump::kMajor;
    if (commit.type == "feat") return Bump::kMinor;
    if (commit.type == "fix" || commit.type == "perf") return Bump::kPatch;

    return Bump::kNone;
}

std::string nextVersion(std::string_view version, Bump bump) {
    if (bump == Bump::kNone) throw std::invalid_argument("nextVersion needs a Bump other than kNone");

    // Build metadata goes first: it may hold a "-" that starts no prerelease.
    const std::string_view without_build = version.substr(0, version.find('+'));
    const std::string_view core = without_build.substr(0, without_build.find('-'));
    const bool is_prerelease = core.size() < without_build.size();
    const VersionNumbers numbers = splitNumbers(core);
    if (is_prerelease && bump <= prereleaseLevel(numbers)) return std::string(core);

    if (bump == Bump::kMajor) return increment(numbers.major) + ".0.0";
    if (bump == Bump::kMinor) return numbers.major + "." + increment(numbers.minor) + ".0";

    return numbers.major + "." + numbers.minor + "." + increment(numbers.patch);
}

std::string versionTag(std::string_view version) {
    return "v" + std::string(version);
}

std::string releaseCommitMessage(std::string_view version) {
    return "chore(release): " + versionTag(version);
}

}  // namespace notch
