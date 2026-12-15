#include "notch/project_rules.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string_view>

namespace notch {
namespace {

bool isLowerOrDigit(char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
}

bool isDigit(char c) {
    return c >= '0' && c <= '9';
}

bool isLetter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool isWhitespace(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

// Returns true when name starts with a lowercase letter or digit and every
// later character is a lowercase letter, a digit or one of extra.
bool isValidLowercaseName(std::string_view name, std::string_view extra) {
    if (name.empty() || !isLowerOrDigit(name.front())) return false;

    return std::all_of(name.begin() + 1, name.end(), [extra](char c) {
        return isLowerOrDigit(c) || extra.find(c) != std::string_view::npos;
    });
}

bool isAllDigits(std::string_view text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), isDigit);
}

// A SemVer numeric identifier: "0", or digits without a leading zero.
bool isNumericIdentifier(std::string_view text) {
    return isAllDigits(text) && (text.size() == 1 || text.front() != '0');
}

// A SemVer identifier: one or more ASCII letters, digits and hyphens.
bool isIdentifier(std::string_view text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) {
        return isLetter(c) || isDigit(c) || c == '-';
    });
}

// Calls accept on each dot-separated part of text, and returns true when
// every call does.
template <typename Accept>
bool allDotSeparated(std::string_view text, Accept accept) {
    while (true) {
        const std::size_t dot = text.find('.');
        if (!accept(text.substr(0, dot))) return false;
        if (dot == std::string_view::npos) return true;

        text.remove_prefix(dot + 1);
    }
}

bool isVersionCore(std::string_view core) {
    if (std::count(core.begin(), core.end(), '.') != 2) return false;

    return allDotSeparated(core, isNumericIdentifier);
}

bool isPreRelease(std::string_view pre_release) {
    return allDotSeparated(pre_release, [](std::string_view identifier) {
        return isIdentifier(identifier) && (!isAllDigits(identifier) || isNumericIdentifier(identifier));
    });
}

bool isBuild(std::string_view build) {
    return allDotSeparated(build, isIdentifier);
}

}  // namespace

bool isValidProjectName(std::string_view name) {
    return isValidLowercaseName(name, "_-");
}

bool isValidTargetName(std::string_view name) {
    return isValidLowercaseName(name, "_:-");
}

bool isValidVersion(std::string_view version) {
    const std::size_t plus = version.find('+');
    if (plus != std::string_view::npos) {
        if (!isBuild(version.substr(plus + 1))) return false;

        version = version.substr(0, plus);
    }

    const std::size_t dash = version.find('-');
    if (dash != std::string_view::npos) {
        if (!isPreRelease(version.substr(dash + 1))) return false;

        version = version.substr(0, dash);
    }

    return isVersionCore(version);
}

bool isValidEnvName(std::string_view name) {
    if (name.empty() || isDigit(name.front())) return false;

    return std::all_of(name.begin(), name.end(), [](char c) {
        return isLetter(c) || isDigit(c) || c == '_';
    });
}

bool isBlankStep(std::string_view step) {
    return std::all_of(step.begin(), step.end(), isWhitespace);
}

std::optional<std::filesystem::path> normalizeCwd(std::string_view cwd) {
    const std::filesystem::path path(cwd);
    if (path.has_root_path()) return std::nullopt;

    std::filesystem::path normal = path.lexically_normal();
    if (!normal.empty() && normal.filename().empty()) {
        normal = normal.parent_path();
    }

    if (normal == ".") return std::filesystem::path();
    if (!normal.empty() && *normal.begin() == "..") return std::nullopt;

    return normal;
}

}  // namespace notch
