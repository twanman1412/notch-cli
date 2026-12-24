// Tests of runVersion with a fixed date, against real repositories and files.
// Only the file writer is sometimes a fake, for writes that fail.

#include "notch/version_command.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

#include <gtest/gtest.h>

#include "git_test_support.h"
#include "notch/cli.h"
#include "notch/files.h"
#include "notch/project.h"
#include "test_support.h"

namespace notch {
namespace {

constexpr std::string_view kDate = "2026-12-24";

struct Result {
    int exit_code;
    std::string out;
    std::string err;
};

Result runWith(const Project &project, bool dry_run, const FileWriter &write_file) {
    std::ostringstream out;
    std::ostringstream err;
    const int exit_code = runVersion(project, VersionOptions{.dry_run = dry_run}, kDate, write_file, out, err);

    return {exit_code, out.str(), err.str()};
}

std::string hash7(const std::string &hash) {
    return hash.substr(0, 7);
}

std::string projectFileText(std::string_view version) {
    return "[project]\nname = \"demo\"\nversion = \"" + std::string(version) + "\"\n";
}

// "<text><path>", as notch prints a path.
std::string withPath(std::string_view text, const std::filesystem::path &path) {
    return std::string(text) + path.string();
}

// A repository with a Project at Version 0.1.0 in its top folder.
class VersionCommandTest : public testing::Test {
protected:
    VersionCommandTest() { setVersion("0.1.0"); }

    void setVersion(std::string_view version) { repository_.dir().write("notch.toml", projectFileText(version)); }

    // Commits something and puts the Version tag of 0.1.0 on it.
    void tagCurrentVersion() {
        repository_.commit("feat: first");
        repository_.tag("v0.1.0");
    }

    std::filesystem::path projectFile() const { return repository_.dir().path() / "notch.toml"; }

    std::filesystem::path changelogFile() const { return repository_.dir().path() / "CHANGELOG.md"; }

    Result runVersionCommand(const FileWriter &write_file = writeFileAtomically) const {
        return runWith(loadProject(projectFile()), false, write_file);
    }

    Result dryRun() const { return runWith(loadProject(projectFile()), true, writeFileAtomically); }

    // The writer that fails for the file called name and really writes others.
    static FileWriter failingFor(std::string_view name) {
        return [name = std::string(name)](const std::filesystem::path &file, std::string_view content) {
            if (file.filename() == name) throw std::system_error(std::make_error_code(std::errc::no_space_on_device));

            writeFileAtomically(file, content);
        };
    }

    static std::string noSpace() { return std::make_error_code(std::errc::no_space_on_device).message(); }

    TestRepository repository_;
};

// Repository

TEST_F(VersionCommandTest, WithoutGitOnThePathFails) {
    repository_.commit("feat: a");
    const TempDir empty;
    const ScopedEnvironmentVariable path("PATH", empty.path().string());

    const Result result = runVersionCommand();

    EXPECT_EQ(result.exit_code, kExitGit);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "notch: git not found on PATH\n");
}

TEST_F(VersionCommandTest, OutsideARepositoryFails) {
    const TempDir elsewhere;
    const Project project = loadProject(elsewhere.write("notch.toml", projectFileText("0.1.0")));

    const Result result = runWith(project, false, writeFileAtomically);

    EXPECT_EQ(result.exit_code, kExitGit);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, withPath("notch: ", elsewhere.path()) + " is not in a git repository\n");
}

TEST_F(VersionCommandTest, WithoutCommitsFails) {
    const Result result = runVersionCommand();

    EXPECT_EQ(result.exit_code, kExitGit);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "notch: the repository has no commits\n");
}

// Commits and Bump

TEST_F(VersionCommandTest, WritesTheNextVersionAndItsChangelogSection) {
    tagCurrentVersion();
    const std::string feature = repository_.commit("feat(run): stream step output");
    const std::string fix = repository_.commit("fix: report a missing folder");
    const std::string docs = repository_.commit("docs: explain Discovery");

    const Result result = runVersionCommand();

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n");
    EXPECT_EQ(result.err, "");
    EXPECT_EQ(readFile(projectFile()), projectFileText("0.2.0"));
    EXPECT_EQ(readFile(changelogFile()),
              "# Changelog\n\n"
              "## 0.2.0 (2026-12-24)\n\n"
              "### Features\n\n- **run:** stream step output (" +
                      hash7(feature) +
                      ")\n\n"
                      "### Bug fixes\n\n- report a missing folder (" +
                      hash7(fix) +
                      ")\n\n"
                      "### Documentation\n\n- explain Discovery (" +
                      hash7(docs) + ")\n\n");
}

TEST_F(VersionCommandTest, TheHighestLevelWinsWhateverTheOrder) {
    tagCurrentVersion();
    repository_.commit("fix: a");
    repository_.commit("feat: b");
    repository_.commit("docs: c");
    repository_.commit("fix: d");

    EXPECT_EQ(runVersionCommand().out, "0.1.0 -> 0.2.0\n");
}

TEST_F(VersionCommandTest, CommitsFromBeforeTheVersionTagDoNotCount) {
    repository_.commit("feat!: x");
    repository_.tag("v0.1.0");
    repository_.commit("fix: y");

    EXPECT_EQ(runVersionCommand().out, "0.1.0 -> 0.1.1\n");
}

TEST_F(VersionCommandTest, WithoutAVersionTagEveryCommitCounts) {
    repository_.commit("feat: a");
    repository_.tag("v0.0.9");
    repository_.commit("fix: b");

    EXPECT_EQ(runVersionCommand().out, "0.1.0 -> 0.2.0\n");
}

TEST_F(VersionCommandTest, OnlyCommitsUnderTheProjectRootCount) {
    const Project project = loadProject(repository_.dir().write("app/notch.toml", projectFileText("0.1.0")));
    repository_.commit("feat: a", "lib/x");
    repository_.commit("fix: b", "app/y");

    const Result result = runWith(project, false, writeFileAtomically);

    EXPECT_EQ(result.out, "0.1.0 -> 0.1.1\n");
    EXPECT_EQ(readFile(project.root / "notch.toml"), projectFileText("0.1.1"));
    EXPECT_TRUE(std::filesystem::exists(project.root / "CHANGELOG.md"));
    EXPECT_FALSE(std::filesystem::exists(changelogFile()));
}

// Nothing to release

TEST_F(VersionCommandTest, OnlyNonReleasableCommitsChangeNothing) {
    repository_.dir().write("CHANGELOG.md", "# Changelog\r\n");
    tagCurrentVersion();
    repository_.commit("docs: a");
    repository_.commit("chore: b");

    const Result result = runVersionCommand();

    EXPECT_EQ(result.exit_code, kExitNothingToRelease);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "notch: no releasable commits since v0.1.0\n");
    EXPECT_EQ(readFile(projectFile()), projectFileText("0.1.0"));
    EXPECT_EQ(readFile(changelogFile()), "# Changelog\r\n");
}

TEST_F(VersionCommandTest, NoCommitsSinceTheVersionTagChangeNothing) {
    tagCurrentVersion();

    const Result result = runVersionCommand();

    EXPECT_EQ(result.exit_code, kExitNothingToRelease);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "notch: no releasable commits since v0.1.0\n");
    EXPECT_EQ(readFile(projectFile()), projectFileText("0.1.0"));
    EXPECT_FALSE(std::filesystem::exists(changelogFile()));
}

TEST_F(VersionCommandTest, NothingToReleaseWithoutAVersionTagNamesTheFirstCommit) {
    repository_.commit("docs: a");

    const Result result = runVersionCommand();

    EXPECT_EQ(result.exit_code, kExitNothingToRelease);
    EXPECT_EQ(result.err, "notch: no releasable commits since the first commit\n");
}

TEST_F(VersionCommandTest, DryRunWithNothingToReleaseNamesSkippedCommitsFirst) {
    tagCurrentVersion();
    const std::string skipped = repository_.commit("wip");

    const Result result = dryRun();

    EXPECT_EQ(result.exit_code, kExitNothingToRelease);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "notch: skipping " + hash7(skipped) +
                                  ": not a Conventional Commit: wip\n"
                                  "notch: no releasable commits since v0.1.0\n");
}

// Parsing

TEST_F(VersionCommandTest, SkippedCommitsAreLeftOutSilently) {
    tagCurrentVersion();
    repository_.commit("Merge branch 'x'");
    repository_.commit("feat:a");
    const std::string fix = repository_.commit("fix: b");

    const Result result = runVersionCommand();

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_EQ(result.out, "0.1.0 -> 0.1.1\n");
    EXPECT_EQ(result.err, "");
    EXPECT_EQ(readFile(changelogFile()), "# Changelog\n\n## 0.1.1 (2026-12-24)\n\n### Bug fixes\n\n- b (" + hash7(fix) + ")\n\n");
}

TEST_F(VersionCommandTest, DryRunNamesEachSkippedCommitByItsFirstLine) {
    tagCurrentVersion();
    const std::string older = repository_.commit("caf\xC3\xA9 first\r\n\r\nfeat: not the first line\r\n");
    repository_.commit("fix: b");
    const std::string newer = repository_.commit("feat(): a\n");

    const Result result = dryRun();

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_EQ(result.err, "notch: skipping " + hash7(newer) +
                                  ": not a Conventional Commit: feat(): a\n"
                                  "notch: skipping " +
                                  hash7(older) + ": not a Conventional Commit: caf\xC3\xA9 first\n");
}

// Dry run

TEST_F(VersionCommandTest, DryRunPrintsTheSectionAndWritesNothing) {
    repository_.dir().write("CHANGELOG.md", "# Changelog\r\n");
    tagCurrentVersion();
    const std::string feature = repository_.commit("feat: a");

    const Result result = dryRun();

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n\n## 0.2.0 (2026-12-24)\n\n### Features\n\n- a (" + hash7(feature) + ")\n\n");
    EXPECT_EQ(result.err, "");
    EXPECT_EQ(readFile(projectFile()), projectFileText("0.1.0"));
    EXPECT_EQ(readFile(changelogFile()), "# Changelog\r\n");
}

TEST_F(VersionCommandTest, DryRunDoesNotOpenTheChangelog) {
    repository_.dir().mkdir("CHANGELOG.md");
    repository_.commit("feat: a");

    const Result result = dryRun();

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_EQ(result.err, "");
}

// Changelog and Project file

TEST_F(VersionCommandTest, NewSectionGoesBeforeThePreviousOne) {
    const std::string before = "# Changelog\r\n\r\nAll changes.\r\n\r\n";
    const std::string after = "## 0.1.0\r\n\r\n- first\r\n";
    repository_.dir().write("CHANGELOG.md", before + after);
    tagCurrentVersion();
    const std::string older = repository_.commit("fix: older");
    const std::string newer = repository_.commit("fix: newer");

    const Result result = runVersionCommand();

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_EQ(readFile(changelogFile()), before +
                                                 "## 0.1.1 (2026-12-24)\n\n### Bug fixes\n\n- newer (" + hash7(newer) +
                                                 ")\n- older (" + hash7(older) + ")\n\n" + after);
}

TEST_F(VersionCommandTest, OnlyTheVersionTokenOfTheProjectFileChanges) {
    const std::string before = "# caf\xC3\xA9\r\n[project]\r\nname   = 'demo'\r\n  version =  ";
    const std::string after = "   # keep\r\n\r\n[targets.a]\r\ncommand = \"echo 0.1.0\"";
    repository_.dir().write("notch.toml", before + "'0.1.0'" + after);
    repository_.commit("feat: a");

    const Result result = runVersionCommand();

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_EQ(readFile(projectFile()), before + "\"0.2.0\"" + after);
    EXPECT_EQ(loadProject(projectFile()).version, "0.2.0");
}

TEST_F(VersionCommandTest, AProjectFileThatLostItsVersionPrintsItsDiagnosticsAndWritesNothing) {
    repository_.commit("feat: a");
    const Project project = loadProject(projectFile());
    const std::string changed = "[project]\nname = \"demo\"\n";
    repository_.dir().write("notch.toml", changed);

    const Result result = runWith(project, false, writeFileAtomically);

    EXPECT_EQ(result.exit_code, kExitProject);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n");
    EXPECT_EQ(result.err, "notch: cannot set the version: the Project file has no project.version string\n");
    EXPECT_EQ(readFile(projectFile()), changed);
    EXPECT_FALSE(std::filesystem::exists(changelogFile()));
}

// Write failures

TEST_F(VersionCommandTest, AChangelogThatIsAFolderCannotBeWritten) {
    repository_.dir().mkdir("CHANGELOG.md");
    repository_.commit("feat: a");

    const Result result = runVersionCommand();

    const std::string prefix = withPath("notch: cannot write ", changelogFile()) + ": ";
    EXPECT_EQ(result.exit_code, kExitWrite);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n");
    EXPECT_TRUE(result.err.starts_with(prefix)) << result.err;
    EXPECT_GT(result.err.size(), prefix.size() + 1);
    EXPECT_EQ(result.err.find('\n'), result.err.size() - 1);
    EXPECT_EQ(readFile(projectFile()), projectFileText("0.1.0"));
}

TEST_F(VersionCommandTest, AFailedChangelogWriteLeavesTheProjectFileAlone) {
    repository_.commit("feat: a");

    const Result result = runVersionCommand(failingFor("CHANGELOG.md"));

    EXPECT_EQ(result.exit_code, kExitWrite);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n");
    EXPECT_EQ(result.err, withPath("notch: cannot write ", changelogFile()) + ": " + noSpace() + "\n");
    EXPECT_EQ(readFile(projectFile()), projectFileText("0.1.0"));
}

TEST_F(VersionCommandTest, AFailedProjectFileWriteNamesTheChangelogAlreadyWritten) {
    const std::string feature = repository_.commit("feat: a");

    const Result result = runVersionCommand(failingFor("notch.toml"));

    EXPECT_EQ(result.exit_code, kExitWrite);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n");
    EXPECT_EQ(result.err, withPath("notch: cannot write ", projectFile()) + ": " + noSpace() + "\n" +
                                  withPath("notch: ", changelogFile()) + " was already written\n");
    EXPECT_EQ(readFile(projectFile()), projectFileText("0.1.0"));
    EXPECT_EQ(readFile(changelogFile()), "# Changelog\n\n## 0.2.0 (2026-12-24)\n\n### Features\n\n- a (" + hash7(feature) + ")\n\n");
}

TEST_F(VersionCommandTest, AnUnreadableProjectFileFailsBeforeAnythingIsWritten) {
    repository_.commit("feat: a");
    const Project project = loadProject(projectFile());
    std::filesystem::remove(projectFile());

    const Result result = runWith(project, false, writeFileAtomically);

    EXPECT_EQ(result.exit_code, kExitWrite);
    EXPECT_TRUE(result.err.starts_with(withPath("notch: cannot write ", projectFile()) + ": ")) << result.err;
    EXPECT_EQ(result.err.find("already written"), std::string::npos);
    EXPECT_FALSE(std::filesystem::exists(projectFile()));
    EXPECT_FALSE(std::filesystem::exists(changelogFile()));
}

// Order of output

TEST_F(VersionCommandTest, TheVersionLineIsPrintedBeforeTheFirstWrite) {
    repository_.commit("feat: a");
    std::ostringstream output;
    std::optional<std::string> printed;
    const FileWriter write_file = [&](const std::filesystem::path &, std::string_view) {
        if (!printed) {
            printed = output.str();
        }
    };

    runVersion(loadProject(projectFile()), VersionOptions{}, kDate, write_file, output, output);

    EXPECT_EQ(printed, "0.1.0 -> 0.2.0\n");
}

TEST_F(VersionCommandTest, DryRunNamesSkippedCommitsBeforeTheVersionLine) {
    const std::string skipped = repository_.commit("wip");
    repository_.commit("feat: a");
    std::ostringstream output;

    runVersion(loadProject(projectFile()), VersionOptions{.dry_run = true}, kDate, writeFileAtomically, output, output);

    EXPECT_TRUE(output.str().starts_with("notch: skipping " + hash7(skipped) + ": not a Conventional Commit: wip\n0.1.0 -> 0.2.0\n")) << output.str();
}

// Date

TEST(VersionCommandDateTest, LocalDateIsWrittenAsYearMonthDay) {
    const std::string date = localDate();

    ASSERT_EQ(date.size(), 10U);
    for (std::size_t i = 0; i < date.size(); ++i) {
        if (i == 4 || i == 7) {
            EXPECT_EQ(date[i], '-') << date;
        } else {
            EXPECT_TRUE(date[i] >= '0' && date[i] <= '9') << date;
        }
    }
}

#ifndef _WIN32
TEST(VersionCommandDateTest, LocalDateFollowsTheTimeZone) {
    // POSIX offsets are west of UTC: these zones are 26 hours apart, so their
    // dates always differ.
    const auto date_in = [](const std::string &zone) {
        const ScopedEnvironmentVariable time_zone("TZ", zone);
        return localDate();
    };

    EXPECT_GT(date_in("EAST-14"), date_in("WEST12"));
}
#endif

}  // namespace
}  // namespace notch
