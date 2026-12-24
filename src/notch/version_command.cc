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
History readHistory(const std::filesystem::path &git, const Project &project) {
    History history;
    const std::string tag = versionTag(project.version);
    if (tagNamesCommit(git, project.root, tag)) {
        history.since = tag;
    }

    history.commits = commitsSince(git, project.root, history.since);
    return history;
}

// Why the repository isn't fit for a Release, or std::nullopt when it is.
// Throws GitError.
std::optional<std::string> releaseRefusal(const std::filesystem::path &git, const std::filesystem::path &root) {
    if (isShallowClone(git, root)) return "this is a shallow clone; fetch the full history and tags first";
    if (!headIsOnBranch(git, root)) return "HEAD is not on a branch";
    if (hasUncommittedChanges(git, root)) return "tracked files have uncommitted changes";

    return std::nullopt;
}

// Prints why a Release is refused. Returns the exit code.
int refuseRelease(std::string_view reason, std::ostream &err) {
    err << "notch: cannot release: " << reason << '\n';
    return kExitReleaseRefused;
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

// One of the two files that get the new Version.
struct FileUpdate {
    std::filesystem::path file;         // as messages name it
    std::optional<std::string> before;  // the content; std::nullopt when the file doesn't exist
    std::string after;                  // the new content
    std::filesystem::path target;       // the file that is really written, with symlinks followed
};

// Thrown when a file can't be read or written. what() is the message for the
// user, without the "notch: " prefix.
class FileError : public std::runtime_error {
public:
    FileError(const std::filesystem::path &file, const std::system_error &error)
        : std::runtime_error("cannot write " + file.string() + ": " + error.code().message()) {}
};

// The Changelog with section added. Throws FileError.
FileUpdate changelogUpdate(const Project &project, std::string_view section) {
    const std::filesystem::path file = project.root / kChangelogFileName;

    try {
        const std::optional<std::string> before = readFileIfPresent(file);
        return {file, before, insertChangelogSection(before, section), writeTarget(file)};
    } catch (const std::system_error &error) {
        throw FileError(file, error);
    }
}

// The Project file with new_version. Throws FileError, and ProjectError when
// the file no longer holds a Version.
FileUpdate projectFileUpdate(const Project &project, std::string_view new_version) {
    try {
        const std::string before = readFile(project.file);
        return {project.file, before, withVersion(before, new_version), writeTarget(project.file)};
    } catch (const std::system_error &error) {
        throw FileError(project.file, error);
    }
}

// Writes update's new content. Throws FileError.
void writeUpdate(const FileUpdate &update, const FileWriter &write_file) {
    try {
        write_file(update.file, update.after);
    } catch (const std::system_error &error) {
        throw FileError(update.file, error);
    }
}

void reportNotRestored(const FileUpdate &update, std::string_view reason, std::ostream &err) {
    err << "notch: cannot restore " << update.file.string() << ": " << reason << '\n';
}

// Undoes a written update: puts the earlier content back, or removes a file
// that didn't exist. Prints a failure to err.
void restoreContent(const FileUpdate &update, const FileWriter &write_file, std::ostream &err) {
    try {
        if (update.before) {
            write_file(update.file, *update.before);
        } else {
            // The target, so that a symlink stays.
            std::filesystem::remove(update.target);
        }
    } catch (const std::system_error &error) {
        reportNotRestored(update, error.code().message(), err);
    }
}

// Prints what git wrote, ended with a newline, and then the failure itself.
void reportGitFailure(const GitError &error, std::ostream &err) {
    err << error.output();
    if (!error.output().empty() && !error.output().ends_with('\n')) {
        err << '\n';
    }

    err << "notch: " << error.what() << '\n';
}

// Writes updates in order. When one fails, prints that to err, and restores
// the ones already written with release, or names them without. Returns the
// exit code.
int writeUpdates(const std::vector<FileUpdate> &updates, bool release, const FileWriter &write_file, std::ostream &err) {
    std::vector<FileUpdate> written;

    try {
        for (const FileUpdate &update : updates) {
            writeUpdate(update, write_file);
            written.push_back(update);
        }
    } catch (const FileError &error) {
        err << "notch: " << error.what() << '\n';
        for (const FileUpdate &update : written) {
            if (release) {
                restoreContent(update, write_file, err);
            } else {
                err << "notch: " << update.file.string() << " was already written\n";
            }
        }
        return kExitWrite;
    }

    return kExitOk;
}

// Commits the written updates and tags that commit with new_version's Version
// tag. A failed commit restores the updates; a failed tag keeps the commit.
// Returns the exit code, after printing any problem to err.
int commitAndTag(const std::filesystem::path &git, const std::filesystem::path &root, const std::string &new_version,
                 const std::vector<FileUpdate> &updates, const FileWriter &write_file, std::ostream &out, std::ostream &err) {
    const std::string message = releaseCommitMessage(new_version);
    const std::string tag = versionTag(new_version);

    std::vector<std::filesystem::path> files;
    for (const FileUpdate &update : updates) {
        files.push_back(update.target);
    }

    std::string commit;
    try {
        commit = commitFiles(git, root, files, message);
    } catch (const GitError &error) {
        reportGitFailure(error, err);
        for (const FileUpdate &update : updates) {
            restoreContent(update, write_file, err);
            try {
                restoreIndexEntry(git, root, update.target);
            } catch (const GitError &index_error) {
                reportNotRestored(update, index_error.what(), err);
            }
        }
        return kExitGit;
    }

    out << "committed " << commit.substr(0, kShortHashLength) << ' ' << message << '\n';

    try {
        createTag(git, root, tag, tag, commit);
    } catch (const GitError &error) {
        reportGitFailure(error, err);
        err << "notch: " << tag << " is committed but not tagged; finish with: git tag -a " << tag << " -m " << tag
            << ' ' << commit << '\n';
        return kExitGit;
    }

    out << "tagged " << tag << '\n';
    return kExitOk;
}

// runVersion, but throws GitError when a git command fails before the first
// write.
int runVersionSteps(const Project &project, const VersionOptions &options, std::string_view date,
                    const FileWriter &write_file, std::ostream &out, std::ostream &err) {
    const std::filesystem::path git = findGit();
    requireWorkTree(git, project.root);
    requireCommits(git, project.root);

    if (options.release) {
        const std::optional<std::string> refusal = releaseRefusal(git, project.root);
        if (refusal) return refuseRelease(*refusal, err);
    }

    const History history = readHistory(git, project);
    const std::vector<ConventionalCommit> commits = parseCommits(history.commits, options.dry_run, err);
    const Bump bump = highestBump(commits);
    if (bump == Bump::kNone) {
        err << "notch: no releasable commits since " << history.since.value_or("the first commit") << '\n';
        return kExitNothingToRelease;
    }

    const std::string new_version = nextVersion(project.version, bump);
    const std::string new_tag = versionTag(new_version);
    if (options.release && tagExists(git, project.root, new_tag)) return refuseRelease("tag " + new_tag + " already exists", err);

    const std::string section = changelogSection(new_version, date, commits);

    out << project.version << " -> " << new_version << '\n';
    if (options.dry_run) {
        out << '\n'
            << section;
        if (options.release) {
            out << "would commit " << releaseCommitMessage(new_version) << '\n'
                << "would tag " << new_tag << '\n';
        }
        return kExitOk;
    }

    std::vector<FileUpdate> updates;
    try {
        updates.push_back(changelogUpdate(project, section));
        updates.push_back(projectFileUpdate(project, new_version));
    } catch (const ProjectError &error) {
        for (const Diagnostic &diagnostic : error.diagnostics()) {
            err << formatDiagnostic(diagnostic) << '\n';
        }
        return kExitProject;
    } catch (const FileError &error) {
        err << "notch: " << error.what() << '\n';
        return kExitWrite;
    }

    const int exit_code = writeUpdates(updates, options.release, write_file, err);
    if (exit_code != kExitOk || !options.release) return exit_code;

    return commitAndTag(git, project.root, new_version, updates, write_file, out, err);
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
    try {
        return runVersionSteps(project, options, date, write_file, out, err);
    } catch (const GitError &error) {
        err << "notch: " << error.what() << '\n';
        return kExitGit;
    }
}

}  // namespace notch
