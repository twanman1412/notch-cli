// Tests of `notch version` as a user runs it: the command line through run,
// real git repositories and real files. The section's date is today's.

#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "git_test_support.h"
#include "notch/cli.h"
#include "notch/files.h"
#include "notch/version_command.h"
#include "test_support.h"

namespace notch {
namespace {

struct Result {
    int exit_code;
    std::string out;
    std::string err;
};

Result runNotch(const std::vector<std::string_view> &args) {
    std::ostringstream out;
    std::ostringstream err;
    const int exit_code = run(args, out, err);

    return {exit_code, out.str(), err.str()};
}

std::string hash7(const std::string &hash) {
    return hash.substr(0, 7);
}

std::string projectFileText(std::string_view version) {
    return "[project]\nname = \"demo\"\nversion = \"" + std::string(version) + "\"\n";
}

// A repository with a Project at Version 0.1.0 in its top folder, which is
// the current folder.
class VersionEndToEndTest : public testing::Test {
protected:
    VersionEndToEndTest()
        : today_(localDate()), current_(repository_.dir().path()) {
        setVersion("0.1.0");
    }

    void setVersion(std::string_view version) { repository_.dir().write("notch.toml", projectFileText(version)); }

    // Commits something and puts the Version tag of 0.1.0 on it.
    void releaseCurrentVersion() {
        repository_.commit("chore: first");
        repository_.tag("v0.1.0");
    }

    std::string projectFile() const { return readFile(repository_.dir().path() / "notch.toml"); }

    std::string changelog() const { return readFile(changelogPath()); }

    std::filesystem::path changelogPath() const { return repository_.dir().path() / "CHANGELOG.md"; }

    // The heading of version's section, dated today. When midnight passed
    // since the test began, text decides which of the two days it is.
    std::string headingIn(const std::string &text, const std::string &version) const {
        const std::string heading = "## " + version + " (" + today_ + ")\n\n";
        if (text.find(heading) != std::string::npos) return heading;

        return "## " + version + " (" + localDate() + ")\n\n";
    }

    TestRepository repository_;

private:
    std::string today_;
    ScopedCurrentPath current_;
};

// Repository

TEST_F(VersionEndToEndTest, WithoutGitOnThePathFails) {
    repository_.commit("feat: a");
    const TempDir empty;
    const ScopedEnvironmentVariable path("PATH", empty.path().string());

    const Result result = runNotch({"version"});

    EXPECT_EQ(result.exit_code, 5);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "notch: git not found on PATH\n");
}

TEST_F(VersionEndToEndTest, OutsideARepositoryFails) {
    const TempDir elsewhere;
    const std::string file = elsewhere.write("notch.toml", projectFileText("0.1.0")).string();

    const Result result = runNotch({"--file", file, "version"});

    EXPECT_EQ(result.exit_code, 5);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "notch: " + elsewhere.path().string() + " is not in a git repository\n");
}

TEST_F(VersionEndToEndTest, WithoutCommitsFails) {
    const Result result = runNotch({"version"});

    EXPECT_EQ(result.exit_code, 5);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "notch: the repository has no commits\n");
}

// Commits and Bump

TEST_F(VersionEndToEndTest, WritesTheNextVersionAndTodaysChangelogSection) {
    releaseCurrentVersion();
    const std::string feature = repository_.commit("feat: a");
    const std::string fix = repository_.commit("fix: b");

    const Result result = runNotch({"version"});

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n");
    EXPECT_EQ(result.err, "");
    EXPECT_EQ(projectFile(), projectFileText("0.2.0"));
    const std::string text = changelog();
    EXPECT_EQ(text, "# Changelog\n\n" + headingIn(text, "0.2.0") +
                            "### Features\n\n- a (" + hash7(feature) +
                            ")\n\n### Bug fixes\n\n- b (" + hash7(fix) + ")\n\n");
}

TEST_F(VersionEndToEndTest, CommitsFromBeforeTheVersionTagDoNotCount) {
    repository_.commit("feat!: x");
    repository_.tag("v0.1.0");
    repository_.commit("fix: y");

    EXPECT_EQ(runNotch({"version"}).out, "0.1.0 -> 0.1.1\n");
}

TEST_F(VersionEndToEndTest, WithoutAVersionTagEveryCommitCounts) {
    setVersion("0.0.0");
    repository_.commit("feat: a");
    repository_.commit("docs: b");

    EXPECT_EQ(runNotch({"version"}).out, "0.0.0 -> 0.1.0\n");
}

TEST_F(VersionEndToEndTest, ATagForAnotherVersionIsIgnored) {
    repository_.commit("feat: a");
    repository_.tag("v0.0.9");
    repository_.commit("fix: b");

    EXPECT_EQ(runNotch({"version"}).out, "0.1.0 -> 0.2.0\n");
}

TEST_F(VersionEndToEndTest, TheCommitMessageAndTheOldVersionDecideTheNextVersion) {
    struct Case {
        std::string version;
        std::string message;
        std::string next;
    };
    const std::vector<Case> cases{
            {"1.2.3", "fix: a", "1.2.4"},
            {"1.2.3", "perf: a", "1.2.4"},
            {"1.2.3", "feat: a", "1.3.0"},
            {"1.2.3", "FEAT: a", "1.3.0"},
            {"1.2.3", "Feat(Run): a", "1.3.0"},
            {"1.2.3", "feat!: a", "2.0.0"},
            {"1.2.3", "refactor(x)!: a", "2.0.0"},
            {"1.2.3", "fix: a\n\nBREAKING CHANGE: b\n", "2.0.0"},
            {"1.2.3", "fix: a\n\nBREAKING-CHANGE: b\n", "2.0.0"},
            {"1.2.3", "fix: a\n\nbreaking change: b\n", "1.2.4"},
            {"0.4.2", "feat!: a", "1.0.0"},
            {"1.0.0+build.5", "fix: a", "1.0.1"},
            {"9999999999999999999999.0.0", "fix: a", "9999999999999999999999.0.1"},
            {"1.0.0-rc.1", "fix: a", "1.0.0"},
            {"1.0.0-rc.1", "feat!: a", "1.0.0"},
            {"1.0.1-rc.1", "fix: a", "1.0.1"},
            {"1.0.1-rc.1", "feat: a", "1.1.0"},
            {"1.1.0-rc.1", "feat: a", "1.1.0"},
            {"1.1.0-rc.1", "feat!: a", "2.0.0"},
    };
    repository_.commit("chore: first");

    for (const Case &test_case : cases) {
        setVersion(test_case.version);
        // Moves the Version tag, so only this case's commit counts.
        repository_.git({"tag", "--force", "--no-sign", "v" + test_case.version});
        repository_.commit(test_case.message);

        const Result result = runNotch({"version"});

        EXPECT_EQ(result.exit_code, 0) << test_case.version << ", " << test_case.message;
        EXPECT_EQ(result.out, test_case.version + " -> " + test_case.next + "\n") << test_case.message;
        EXPECT_EQ(projectFile(), projectFileText(test_case.next)) << test_case.message;
    }
}

TEST_F(VersionEndToEndTest, TheHighestLevelWins) {
    releaseCurrentVersion();
    repository_.commit("fix: a");
    repository_.commit("feat: b");
    repository_.commit("docs: c");

    EXPECT_EQ(runNotch({"version"}).out, "0.1.0 -> 0.2.0\n");
}

TEST_F(VersionEndToEndTest, OnlyCommitsUnderTheProjectRootCount) {
    const std::string file = repository_.dir().write("app/notch.toml", projectFileText("0.1.0")).string();
    repository_.commit("feat: a", "lib/x");
    repository_.commit("fix: b", "app/y");

    const Result result = runNotch({"--file", file, "version"});

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(result.out, "0.1.0 -> 0.1.1\n");
}

TEST_F(VersionEndToEndTest, AMergedBranchCountsWhenTheOtherSideHadItsChange) {
    releaseCurrentVersion();
    repository_.git({"switch", "--quiet", "-c", "side"});
    repository_.commit("feat: on side", "same.txt");
    repository_.git({"switch", "--quiet", "main"});
    repository_.commit("fix: on main", "same.txt");
    repository_.git({"merge", "--quiet", "--no-ff", "-m", "Merge branch 'side'", "side"});

    EXPECT_EQ(runNotch({"version"}).out, "0.1.0 -> 0.2.0\n");
}

TEST_F(VersionEndToEndTest, OnlyTheSquashCommitOfASquashMergeCounts) {
    releaseCurrentVersion();
    repository_.git({"switch", "--quiet", "-c", "side"});
    repository_.commit("feat: one", "side.txt");
    repository_.git({"switch", "--quiet", "main"});
    repository_.git({"merge", "--quiet", "--squash", "side"});
    repository_.commit("fix: squashed");

    EXPECT_EQ(runNotch({"version"}).out, "0.1.0 -> 0.1.1\n");
}

// Nothing to release

TEST_F(VersionEndToEndTest, NothingToReleaseExitsWithFourAndChangesNothing) {
    releaseCurrentVersion();
    repository_.commit("docs: a");
    repository_.commit("chore: b");

    for (const std::vector<std::string_view> &args : {std::vector<std::string_view>{"version"}, {"version", "--dry-run"}}) {
        const Result result = runNotch(args);

        EXPECT_EQ(result.exit_code, 4);
        EXPECT_EQ(result.out, "");
        EXPECT_EQ(result.err, "notch: no releasable commits since v0.1.0\n");
        EXPECT_EQ(projectFile(), projectFileText("0.1.0"));
        EXPECT_FALSE(std::filesystem::exists(changelogPath()));
    }
}

// Parsing and dry run

TEST_F(VersionEndToEndTest, DryRunNamesSkippedCommitsPrintsTheSectionAndWritesNothing) {
    repository_.dir().write("CHANGELOG.md", "# Changelog\r\n");
    releaseCurrentVersion();
    const std::string fix = repository_.commit("fix: b");
    std::string skipped;
    for (const std::string message : {"Merge branch 'x'", "wip", "feat:a", "feat: ", "feat(): a", "fe-at: a"}) {
        const std::string hash = repository_.commit(message);
        skipped = "notch: skipping " + hash7(hash) + ": not a Conventional Commit: " + message + "\n" + skipped;
    }

    const Result result = runNotch({"version", "--dry-run"});

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(result.out, "0.1.0 -> 0.1.1\n\n" + headingIn(result.out, "0.1.1") +
                                  "### Bug fixes\n\n- b (" + hash7(fix) + ")\n\n");
    EXPECT_EQ(result.err, skipped);
    EXPECT_EQ(projectFile(), projectFileText("0.1.0"));
    EXPECT_EQ(changelog(), "# Changelog\r\n");
}

// Changelog

TEST_F(VersionEndToEndTest, ABreakingNoteIsJoinedAndStopsAtTheNextFooter) {
    releaseCurrentVersion();
    const std::string first = repository_.commit("feat!: a\n\nBREAKING CHANGE: one\ntwo\nCo-Authored-By: x\n");
    const std::string second = repository_.commit("feat(cli)!: b\n\nBREAKING CHANGE: three\nRefs #1\n");

    const Result result = runNotch({"version", "--dry-run"});

    EXPECT_EQ(result.out, "0.1.0 -> 1.0.0\n\n" + headingIn(result.out, "1.0.0") +
                                  "### Breaking changes\n\n- **cli:** b (" + hash7(second) +
                                  ")\n  three\n- a (" + hash7(first) + ")\n  one two\n\n");
}

// Rewriting notch.toml

TEST_F(VersionEndToEndTest, OnlyTheVersionTokenChangesAndProjectPrintsTheNewVersion) {
    const std::string before = "# The Project\n[project]\nname   = 'demo'\n  version =  ";
    const std::string after = "   # keep 0.1.0\n\n\n[targets.a]\ncommand = \"echo 0.1.0\"\n";
    repository_.dir().write("notch.toml", before + "'0.1.0'" + after);
    repository_.commit("feat: a");

    const Result result = runNotch({"version"});
    const Result project = runNotch({"project"});

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(projectFile(), before + "\"0.2.0\"" + after);
    EXPECT_EQ(project.exit_code, 0);
    EXPECT_NE(project.out.find("\nversion: 0.2.0\n"), std::string::npos) << project.out;
}

// Write failures

TEST_F(VersionEndToEndTest, AChangelogThatIsAFolderCannotBeWritten) {
    repository_.dir().mkdir("CHANGELOG.md");
    repository_.commit("feat: a");

    const Result result = runNotch({"version"});

    EXPECT_EQ(result.exit_code, 6);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n");
    EXPECT_TRUE(result.err.starts_with("notch: cannot write " + changelogPath().string() + ": ")) << result.err;
    EXPECT_EQ(projectFile(), projectFileText("0.1.0"));
}

}  // namespace
}  // namespace notch
