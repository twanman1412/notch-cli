// notch/versioning.h is this file's own header. clang-format would move it
// into the project group, since its name differs from this file's.
// clang-format off
#include "notch/versioning.h"
// clang-format on

#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace notch {
namespace {

struct Heading {
    std::string_view type;
    std::string_view text;
};

// The types with their own heading, in Changelog order.
constexpr std::array kHeadings = {
        Heading{"feat", "Features"},
        Heading{"fix", "Bug fixes"},
        Heading{"perf", "Performance"},
        Heading{"revert", "Reverts"},
        Heading{"refactor", "Refactoring"},
        Heading{"docs", "Documentation"},
        Heading{"test", "Tests"},
        Heading{"build", "Build"},
        Heading{"ci", "CI"},
        Heading{"style", "Styles"},
        Heading{"chore", "Chores"},
};

constexpr std::size_t kShortHashLength = 7;

// The Changelog lines for one commit.
std::string entryFor(const ConventionalCommit &commit) {
    std::string entry = "- ";
    if (!commit.scope.empty()) {
        entry += "**" + commit.scope + ":** ";
    }
    entry += commit.subject + " (" + commit.hash.substr(0, kShortHashLength) + ")\n";

    if (!commit.breaking_note.empty()) {
        entry += "  " + commit.breaking_note + "\n";
    }

    return entry;
}

// A heading with its entries and the blank line that ends them, or nothing
// when there are no entries.
std::string groupOf(std::string_view heading, std::string_view entries) {
    if (entries.empty()) return "";

    std::string group = "### ";
    group += heading;
    group += "\n\n";
    group += entries;
    group += "\n";

    return group;
}

// The offset of the first line that starts with "## ", or npos.
std::size_t findVersionHeading(std::string_view text) {
    if (text.starts_with("## ")) return 0;

    const std::size_t newline = text.find("\n## ");
    if (newline == std::string_view::npos) return newline;

    return newline + 1;
}

// The newlines that make text end in a blank line; none when text is empty.
std::string_view missingNewlines(std::string_view text) {
    if (text.empty() || text == "\n" || text == "\r\n") return "";
    if (text.ends_with("\n\n") || text.ends_with("\n\r\n")) return "";
    if (text.ends_with('\n')) return "\n";

    return "\n\n";
}

}  // namespace

std::string changelogSection(std::string_view version, std::string_view date,
                             std::span<const ConventionalCommit> commits) {
    std::string breaking;
    std::map<std::string, std::string, std::less<>> entries_by_type;
    for (const ConventionalCommit &commit : commits) {
        std::string &entries = commit.breaking ? breaking : entries_by_type[commit.type];
        entries += entryFor(commit);
    }

    std::string section = "## ";
    section += version;
    section += " (";
    section += date;
    section += ")\n\n";
    section += groupOf("Breaking changes", breaking);

    for (const Heading &heading : kHeadings) {
        const auto found = entries_by_type.find(heading.type);
        if (found == entries_by_type.end()) continue;

        section += groupOf(heading.text, found->second);
        entries_by_type.erase(found);
    }

    // The types left over have no heading of their own. The map sorts them.
    for (const auto &[type, entries] : entries_by_type) {
        section += groupOf(type, entries);
    }

    return section;
}

std::string insertChangelogSection(const std::optional<std::string> &existing, std::string_view section) {
    if (!existing) return "# Changelog\n\n" + std::string(section);

    std::string content = *existing;
    const std::size_t heading = findVersionHeading(content);
    if (heading != std::string::npos) return content.insert(heading, section);

    content += missingNewlines(content);
    content += section;

    return content;
}

}  // namespace notch
