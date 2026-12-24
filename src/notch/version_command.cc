#include "notch/version_command.h"

#include <time.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "notch/cli.h"
#include "notch/files.h"
#include "notch/git.h"
#include "notch/project.h"
#include "notch/versioning.h"

namespace notch {
namespace {

constexpr std::size_t kShortHashLength = 7;

// The commits that count towards the next Version.
struct History {
    std::optional<std::string> since;  // the Version tag; std::nullopt when there is none
    std::vector<Commit> commits;       // newest first
};

// Reads the commits since project's Version tag. Throws GitError.
History readHistory(const Project &project) {
    const std::filesystem::path git = findGit();
    requireWorkTree(git, project.root);
    requireCommits(git, project.root);

    History history;
    const std::string tag = versionTag(project.version);
    if (tagNamesCommit(git, project.root, tag)) {
        history.since = tag;
    }

    history.commits = commitsSince(git, project.root, history.since);
    return history;
}

// The first line of message, without its line ending.
std::string_view firstLine(std::string_view message) {
    std::string_view line = message.substr(0, message.find('\n'));
    if (line.ends_with('\r')) {
        line.remove_suffix(1);
    }

    return line;
}

// Parses commits, keeping their order and leaving out those that are not
// Conventional Commits. With report_skipped, names each of those on err.
std::vector<ConventionalCommit> parseCommits(const std::vector<Commit> &commits, bool report_skipped, std::ostream &err) {
    std::vector<ConventionalCommit> parsed;
    for (const Commit &commit : commits) {
        if (const std::optional<ConventionalCommit> conventional = parseConventionalCommit(commit)) {
            parsed.push_back(*conventional);
        } else if (report_skipped) {
            err << "notch: skipping " << commit.hash.substr(0, kShortHashLength)
                << ": not a Conventional Commit: " << firstLine(commit.message) << '\n';
        }
    }

    return parsed;
}

// The highest level any of commits asks for.
Bump highestBump(const std::vector<ConventionalCommit> &commits) {
    Bump highest = Bump::kNone;
    for (const ConventionalCommit &commit : commits) {
        highest = std::max(highest, bumpFor(commit));
    }

    return highest;
}

// The whole content of file, or std::nullopt when it doesn't exist. Throws
// std::system_error when it can't be read.
std::optional<std::string> readFileIfPresent(const std::filesystem::path &file) {
    try {
        return readFile(file);
    } catch (const std::system_error &error) {
        if (error.code() == std::errc::no_such_file_or_directory) return std::nullopt;

        throw;
    }
}

// Writes section to the Changelog and new_version to the Project file.
// Returns the exit code, after printing any problem to err.
int writeVersion(const Project &project, std::string_view new_version, std::string_view section,
                 const FileWriter &write_file, std::ostream &err) {
    const std::filesystem::path changelog_file = project.root / kChangelogFileName;
    bool changelog_written = false;

    // The file being read or written, for the message when that fails.
    std::filesystem::path current = changelog_file;

    try {
        const std::string changelog = insertChangelogSection(readFileIfPresent(changelog_file), section);
        current = project.file;
        const std::string project_text = withVersion(readFile(project.file), new_version);

        current = changelog_file;
        write_file(changelog_file, changelog);
        changelog_written = true;

        current = project.file;
        write_file(project.file, project_text);
    } catch (const ProjectError &error) {
        for (const Diagnostic &diagnostic : error.diagnostics()) {
            err << formatDiagnostic(diagnostic) << '\n';
        }
        return kExitProject;
    } catch (const std::system_error &error) {
        err << "notch: cannot write " << current.string() << ": " << error.code().message() << '\n';
        if (changelog_written) {
            err << "notch: " << changelog_file.string() << " was already written\n";
        }
        return kExitWrite;
    }

    return kExitOk;
}

}  // namespace

std::string localDate() {
    const time_t now = time(nullptr);
    tm local{};
#ifdef _WIN32
    const bool converted = localtime_s(&local, &now) == 0;
#else
    // localtime_r, unlike localtime, need not read the time zone itself.
    tzset();
    const bool converted = localtime_r(&now, &local) != nullptr;
#endif
    if (!converted) throw std::runtime_error("cannot read the local time");

    std::array<char, 32> date{};
    const std::size_t length = strftime(date.data(), date.size(), "%Y-%m-%d", &local);
    if (length == 0) throw std::runtime_error("cannot read the local time");

    return std::string(date.data(), length);
}

int runVersion(const Project &project, const VersionOptions &options, std::string_view date,
               const FileWriter &write_file, std::ostream &out, std::ostream &err) {
    History history;
    try {
        history = readHistory(project);
    } catch (const GitError &error) {
        err << "notch: " << error.what() << '\n';
        return kExitGit;
    }

    const std::vector<ConventionalCommit> commits = parseCommits(history.commits, options.dry_run, err);
    const Bump bump = highestBump(commits);
    if (bump == Bump::kNone) {
        err << "notch: no releasable commits since " << history.since.value_or("the first commit") << '\n';
        return kExitNothingToRelease;
    }

    const std::string new_version = nextVersion(project.version, bump);
    const std::string section = changelogSection(new_version, date, commits);

    out << project.version << " -> " << new_version << '\n';
    if (options.dry_run) {
        out << '\n'
            << section;
        return kExitOk;
    }

    return writeVersion(project, new_version, section, write_file, err);
}

}  // namespace notch
