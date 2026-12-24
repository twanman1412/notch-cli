#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "notch/versioning.h"

namespace notch {
namespace {

constexpr const char *kHash = "abc1234def5678900000000000000000000000ff";
constexpr const char *kSection = "## 0.2.0 (2026-12-24)\n\n### Features\n\n- a (abc1234)\n\n";

// A commit that is not breaking and has no scope.
ConventionalCommit commitOf(const std::string &type, const std::string &subject) {
    return {kHash, type, "", subject, false, ""};
}

std::string sectionOf(const std::vector<ConventionalCommit> &commits) {
    return changelogSection("0.2.0", "2026-12-24", commits);
}

TEST(ChangelogSectionTest, ListsCommitsUnderTheVersionAndTheirHeadings) {
    const std::vector<ConventionalCommit> commits = {
            {"c3d4e5f000000000000000000000000000000000", "docs", "", "explain Discovery", false, ""},
            {"b2c3d4e000000000000000000000000000000000", "fix", "run", "report a missing cwd folder", false, ""},
            {"a1b2c3d000000000000000000000000000000000", "feat", "run", "stream step output", false, ""},
    };

    EXPECT_EQ(sectionOf(commits),
              "## 0.2.0 (2026-12-24)\n"
              "\n"
              "### Features\n"
              "\n"
              "- **run:** stream step output (a1b2c3d)\n"
              "\n"
              "### Bug fixes\n"
              "\n"
              "- **run:** report a missing cwd folder (b2c3d4e)\n"
              "\n"
              "### Documentation\n"
              "\n"
              "- explain Discovery (c3d4e5f)\n"
              "\n");
}

TEST(ChangelogSectionTest, KnownTypesComeInFixedOrderThenOthersAlphabetically) {
    const std::vector<ConventionalCommit> commits = {
            commitOf("zeta", "s"),
            commitOf("chore", "s"),
            commitOf("style", "s"),
            commitOf("ci", "s"),
            commitOf("build", "s"),
            commitOf("test", "s"),
            commitOf("alpha", "s"),
            commitOf("docs", "s"),
            commitOf("refactor", "s"),
            commitOf("revert", "s"),
            commitOf("perf", "s"),
            commitOf("fix", "s"),
            commitOf("feat", "s"),
            {kHash, "feat", "", "s", true, ""},
    };

    std::string expected = "## 0.2.0 (2026-12-24)\n\n";
    for (const std::string heading : {"Breaking changes", "Features", "Bug fixes", "Performance", "Reverts", "Refactoring", "Documentation",
                                      "Tests", "Build", "CI", "Styles", "Chores", "alpha", "zeta"}) {
        expected += "### " + heading + "\n\n- s (abc1234)\n\n";
    }

    EXPECT_EQ(sectionOf(commits), expected);
}

TEST(ChangelogSectionTest, EntriesKeepCommitOrderWithinASection) {
    const std::vector<ConventionalCommit> commits = {
            commitOf("fix", "newest"),
            commitOf("other", "newer"),
            commitOf("fix", "middle"),
            commitOf("other", "older"),
            commitOf("fix", "a oldest"),
    };

    EXPECT_EQ(sectionOf(commits),
              "## 0.2.0 (2026-12-24)\n\n"
              "### Bug fixes\n\n- newest (abc1234)\n- middle (abc1234)\n- a oldest (abc1234)\n\n"
              "### other\n\n- newer (abc1234)\n- older (abc1234)\n\n");
}

TEST(ChangelogSectionTest, ABreakingCommitIsListedOnlyUnderBreakingChangesWithItsNote) {
    const std::vector<ConventionalCommit> commits = {
            {kHash, "feat", "cli", "drop --old", true, "use --new instead"},
            {kHash, "zeta", "", "no note", true, ""},
            commitOf("feat", "add --new"),
    };

    EXPECT_EQ(sectionOf(commits),
              "## 0.2.0 (2026-12-24)\n\n"
              "### Breaking changes\n\n"
              "- **cli:** drop --old (abc1234)\n"
              "  use --new instead\n"
              "- no note (abc1234)\n\n"
              "### Features\n\n- add --new (abc1234)\n\n");
}

TEST(ChangelogSectionTest, TextIsNotEscapedForMarkdown) {
    const std::vector<ConventionalCommit> commits = {{kHash, "fix", "a_b*", "keep `x` <y> [z]", true, "*note* _here_"}};

    EXPECT_EQ(sectionOf(commits),
              "## 0.2.0 (2026-12-24)\n\n"
              "### Breaking changes\n\n- **a_b*:** keep `x` <y> [z] (abc1234)\n  *note* _here_\n\n");
}

TEST(ChangelogInsertTest, AMissingFileIsCreatedWithATitle) {
    EXPECT_EQ(insertChangelogSection(std::nullopt, kSection), std::string("# Changelog\n\n") + kSection);
}

TEST(ChangelogInsertTest, TheSectionGoesBeforeTheFirstVersionHeading) {
    const std::string intro = "# Changelog\n\nAll  changes.\n\n";
    const std::string versions = "## 0.1.0 (2026-01-01)\n\n- x\n\n## 0.0.1\n\n- y";

    EXPECT_EQ(insertChangelogSection(intro + versions, kSection), intro + kSection + versions);
}

TEST(ChangelogInsertTest, AVersionHeadingOnTheFirstLineComesAfterTheSection) {
    const std::string existing = "## 0.1.0\n\n- x\n";

    EXPECT_EQ(insertChangelogSection(existing, kSection), kSection + existing);
}

TEST(ChangelogInsertTest, OnlyALineStartingWithTwoHashesAndASpaceIsAVersionHeading) {
    const std::string intro = "# Changelog\n\n### Notes\n\n##none\n\nsee ## here\n ## indented\n\n";
    const std::string versions = "## 0.1.0\n";

    EXPECT_EQ(insertChangelogSection(intro + versions, kSection), intro + kSection + versions);
}

TEST(ChangelogInsertTest, WithoutAVersionHeadingTheSectionIsAppendedAfterOneBlankLine) {
    const std::string expected = std::string("# Changelog\n\n") + kSection;

    EXPECT_EQ(insertChangelogSection("# Changelog", kSection), expected);
    EXPECT_EQ(insertChangelogSection("# Changelog\n", kSection), expected);
    EXPECT_EQ(insertChangelogSection("# Changelog\n\n", kSection), expected);
}

TEST(ChangelogInsertTest, ExtraTrailingBlankLinesAreKept) {
    EXPECT_EQ(insertChangelogSection("# Changelog\n\n\n", kSection), std::string("# Changelog\n\n\n") + kSection);
}

TEST(ChangelogInsertTest, AnEmptyFileHoldsOnlyTheSection) {
    EXPECT_EQ(insertChangelogSection("", kSection), kSection);
}

TEST(ChangelogInsertTest, CrlfLineEndingsAreKeptBeforeAVersionHeading) {
    const std::string intro = "# Changelog\r\n\r\n";
    const std::string versions = "## 0.1.0\r\n\r\n- x\r\n";

    EXPECT_EQ(insertChangelogSection(intro + versions, kSection), intro + kSection + versions);
}

TEST(ChangelogInsertTest, CrlfLineEndingsCountTowardsTheBlankLineWhenAppending) {
    EXPECT_EQ(insertChangelogSection("# Changelog\r\n", kSection), std::string("# Changelog\r\n\n") + kSection);
    EXPECT_EQ(insertChangelogSection("# Changelog\r\n\r\n", kSection), std::string("# Changelog\r\n\r\n") + kSection);
}

}  // namespace
}  // namespace notch
