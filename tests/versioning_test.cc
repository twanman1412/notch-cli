#include "notch/versioning.h"

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "notch/git.h"

namespace notch {
namespace {

constexpr const char *kHash = "a1b2c3d4e5f60718293a4b5c6d7e8f9001122334";

std::optional<ConventionalCommit> parse(const std::string &message) {
    return parseConventionalCommit(Commit{kHash, message});
}

// The Bump message asks for. Throws std::bad_optional_access when it doesn't parse.
Bump bumpOf(const std::string &message) {
    return bumpFor(parse(message).value());
}

// The breaking note of message. Throws std::bad_optional_access when it doesn't parse.
std::string noteOf(const std::string &message) {
    return parse(message).value().breaking_note;
}

TEST(VersioningTest, ParsingAHeaderWithoutScopeFillsTypeAndSubject) {
    const std::optional<ConventionalCommit> commit = parse("fix: report a missing folder\n");

    ASSERT_TRUE(commit.has_value());
    EXPECT_EQ(commit->hash, kHash);
    EXPECT_EQ(commit->type, "fix");
    EXPECT_EQ(commit->scope, "");
    EXPECT_EQ(commit->subject, "report a missing folder");
    EXPECT_FALSE(commit->breaking);
    EXPECT_EQ(commit->breaking_note, "");
}

TEST(VersioningTest, ParsingLowercasesTheTypeButKeepsTheScope) {
    const std::optional<ConventionalCommit> upper = parse("FEAT: a");
    const std::optional<ConventionalCommit> mixed = parse("Feat(Run): a");

    ASSERT_TRUE(upper.has_value());
    EXPECT_EQ(upper->type, "feat");
    ASSERT_TRUE(mixed.has_value());
    EXPECT_EQ(mixed->type, "feat");
    EXPECT_EQ(mixed->scope, "Run");
}

TEST(VersioningTest, ParsingAcceptsAnyScopeCharacterButParentheses) {
    const std::optional<ConventionalCommit> commit = parse("fix(my api/v2: é!): a");

    ASSERT_TRUE(commit.has_value());
    EXPECT_EQ(commit->scope, "my api/v2: é!");
    EXPECT_EQ(commit->subject, "a");
    EXPECT_FALSE(commit->breaking);
}

TEST(VersioningTest, ParsingTrimsWhitespaceAroundTheSubject) {
    const std::optional<ConventionalCommit> commit = parse("feat:  \t add: a thing \t\r\n\r\nbody\r\n");

    ASSERT_TRUE(commit.has_value());
    EXPECT_EQ(commit->subject, "add: a thing");
}

TEST(VersioningTest, ParsingAnExclamationMarkMarksABreakingChangeWithoutANote) {
    for (const std::string message : {"feat!: a", "refactor(x)!: a"}) {
        const std::optional<ConventionalCommit> commit = parse(message);

        ASSERT_TRUE(commit.has_value()) << message;
        EXPECT_TRUE(commit->breaking) << message;
        EXPECT_EQ(commit->subject, "a") << message;
        EXPECT_EQ(commit->breaking_note, "") << message;
    }
}

TEST(VersioningTest, ParsingRejectsAFirstLineThatIsNotAConventionalHeader) {
    const std::vector<std::string> messages{
            "",
            "Merge branch 'x'",
            "wip",
            "feat",
            "feat:",
            "feat:a",
            "feat:\ta",
            "feat: ",
            "feat:   \r\n",
            "feat(): a",
            "feat(a: b",
            "feat(a)b: c",
            "feat(a(b)): c",
            "feat(a)(b): c",
            "feat(a\nb): c",
            "fe-at: a",
            "féat: a",
            "feat2: a",
            ": a",
            "!: a",
            "(x): a",
            " feat: a",
            "feat : a",
            "feat (x): a",
            "feat!!: a",
            "feat!(x): a",
            "wip\n\nfeat: a",
            "\nfeat: a",
    };

    for (const std::string &message : messages) {
        EXPECT_FALSE(parse(message).has_value()) << "message: '" << message << "'";
    }
}

TEST(VersioningTest, ParsingABreakingFooterMarksABreakingChangeWithItsNote) {
    for (const std::string token : {"BREAKING CHANGE", "BREAKING-CHANGE"}) {
        const std::optional<ConventionalCommit> commit = parse("fix: a\n\nbody\n\n" + token + ": b\n");

        ASSERT_TRUE(commit.has_value()) << token;
        EXPECT_TRUE(commit->breaking) << token;
        EXPECT_EQ(commit->breaking_note, "b") << token;
    }
}

TEST(VersioningTest, ParsingKeepsTheNoteOfACommitAlsoMarkedWithAnExclamationMark) {
    EXPECT_EQ(noteOf("feat!: a\n\nBREAKING CHANGE: b"), "b");
}

TEST(VersioningTest, ParsingIgnoresLinesThatOnlyResembleABreakingFooter) {
    const std::vector<std::string> messages{
            "fix: a\n\nbreaking change: b",
            "fix: a\n\nBreaking Change: b",
            "fix: a\n\nBREAKING CHANGE b",
            "fix: a\n\nBREAKING CHANGE:b",
            "fix: a\n\nBREAKING CHANGE #1",
            "fix: a\n\n BREAKING CHANGE: b",
            "fix: a\n\nno BREAKING CHANGE: b",
            "fix: a\nBREAKING CHANGE: b",
    };

    for (const std::string &message : messages) {
        const std::optional<ConventionalCommit> commit = parse(message);

        ASSERT_TRUE(commit.has_value()) << message;
        EXPECT_FALSE(commit->breaking) << message;
        EXPECT_EQ(commit->breaking_note, "") << message;
    }
}

TEST(VersioningTest, ParsingJoinsTheLinesOfABreakingNoteWithOneSpace) {
    EXPECT_EQ(noteOf("feat!: a\n\nBREAKING CHANGE: first line\nsecond line\nthird line\n"), "first line second line third line");
    EXPECT_EQ(noteOf("feat!: a\r\n\r\nBREAKING CHANGE: first line\r\nsecond line\r\n"), "first line second line");
}

TEST(VersioningTest, ParsingEndsABreakingNoteAtABlankLine) {
    EXPECT_EQ(noteOf("feat: a\n\nBREAKING CHANGE: b\n\nmore"), "b");
    EXPECT_EQ(noteOf("feat: a\n\nBREAKING CHANGE: b\n \t\nmore"), "b");
    EXPECT_EQ(noteOf("feat: a\r\n\r\nBREAKING CHANGE: b\r\n\r\nmore"), "b");
}

TEST(VersioningTest, ParsingEndsABreakingNoteAtTheNextFooterLine) {
    for (const std::string footer : {"Co-Authored-By: x", "Refs #1", "Issue2: x", "BREAKING CHANGE #1"}) {
        EXPECT_EQ(noteOf("feat: a\n\nBREAKING CHANGE: b\n" + footer + "\nmore"), "b") << footer;
    }
}

TEST(VersioningTest, ParsingContinuesABreakingNoteOverLinesThatAreNotFooters) {
    for (const std::string line : {"see also: x", "Refs#1", "note:x", "#1", ": x", "é: x"}) {
        EXPECT_EQ(noteOf("feat: a\n\nBREAKING CHANGE: b\n" + line), "b " + line) << line;
    }
}

TEST(VersioningTest, ParsingJoinsTheNotesOfSeveralBreakingFooters) {
    EXPECT_EQ(noteOf("feat: a\n\nBREAKING CHANGE: b\nBREAKING CHANGE: c"), "b c");
    EXPECT_EQ(noteOf("feat: a\n\nBREAKING CHANGE: b\nRefs #1\n\nBREAKING-CHANGE: c\nd"), "b c d");
}

TEST(VersioningTest, BumpForABreakingChangeIsMajorWhateverTheType) {
    EXPECT_EQ(bumpOf("feat!: a"), Bump::kMajor);
    EXPECT_EQ(bumpOf("refactor(x)!: a"), Bump::kMajor);
    EXPECT_EQ(bumpOf("fix: a\n\nBREAKING CHANGE: b"), Bump::kMajor);
    EXPECT_EQ(bumpOf("docs: a\n\nBREAKING-CHANGE: b"), Bump::kMajor);
}

TEST(VersioningTest, BumpForAFeatureIsMinor) {
    EXPECT_EQ(bumpOf("feat: a"), Bump::kMinor);
    EXPECT_EQ(bumpOf("Feat(Run): a"), Bump::kMinor);
}

TEST(VersioningTest, BumpForAFixOrPerformanceChangeIsPatch) {
    EXPECT_EQ(bumpOf("fix: a"), Bump::kPatch);
    EXPECT_EQ(bumpOf("perf: a"), Bump::kPatch);
    EXPECT_EQ(bumpOf("fix: a\n\nbreaking change: b"), Bump::kPatch);
}

TEST(VersioningTest, BumpForAnyOtherTypeIsNone) {
    for (const std::string type : {"docs", "chore", "refactor", "revert", "test", "build", "ci", "style", "feature", "zeta"}) {
        EXPECT_EQ(bumpOf(type + ": a"), Bump::kNone) << type;
    }
}

TEST(VersioningTest, NextVersionRaisesTheBumpedNumberAndResetsTheLowerOnes) {
    EXPECT_EQ(nextVersion("1.2.3", Bump::kPatch), "1.2.4");
    EXPECT_EQ(nextVersion("1.2.3", Bump::kMinor), "1.3.0");
    EXPECT_EQ(nextVersion("1.2.3", Bump::kMajor), "2.0.0");
}

TEST(VersioningTest, NextVersionUsesTheSameRulesBelowOne) {
    EXPECT_EQ(nextVersion("0.0.0", Bump::kMinor), "0.1.0");
    EXPECT_EQ(nextVersion("0.4.2", Bump::kPatch), "0.4.3");
    EXPECT_EQ(nextVersion("0.4.2", Bump::kMajor), "1.0.0");
}

TEST(VersioningTest, NextVersionCarriesOverNines) {
    EXPECT_EQ(nextVersion("0.0.9", Bump::kPatch), "0.0.10");
    EXPECT_EQ(nextVersion("0.99.0", Bump::kMinor), "0.100.0");
    EXPECT_EQ(nextVersion("199.0.0", Bump::kMajor), "200.0.0");
}

TEST(VersioningTest, NextVersionHandlesNumbersOfAnyLength) {
    EXPECT_EQ(nextVersion("9999999999999999999999.0.0", Bump::kPatch), "9999999999999999999999.0.1");
    EXPECT_EQ(nextVersion("9999999999999999999999.0.0", Bump::kMajor), "10000000000000000000000.0.0");
}

TEST(VersioningTest, NextVersionDropsBuildMetadata) {
    EXPECT_EQ(nextVersion("1.0.0+build.5", Bump::kPatch), "1.0.1");
    EXPECT_EQ(nextVersion("1.0.0-rc.1+build.5", Bump::kPatch), "1.0.0");
}

TEST(VersioningTest, NextVersionDoesNotTakeAHyphenInBuildMetadataForAPrerelease) {
    EXPECT_EQ(nextVersion("1.0.0+build-5", Bump::kPatch), "1.0.1");
}

TEST(VersioningTest, NextVersionGraduatesAPrereleaseWhenTheBumpIsAtMostItsLevel) {
    EXPECT_EQ(nextVersion("1.0.0-rc.1", Bump::kPatch), "1.0.0");
    EXPECT_EQ(nextVersion("1.0.0-rc.1", Bump::kMinor), "1.0.0");
    EXPECT_EQ(nextVersion("1.0.0-rc.1", Bump::kMajor), "1.0.0");
    EXPECT_EQ(nextVersion("1.1.0-rc.1", Bump::kPatch), "1.1.0");
    EXPECT_EQ(nextVersion("1.1.0-rc.1", Bump::kMinor), "1.1.0");
    EXPECT_EQ(nextVersion("1.0.1-rc.1", Bump::kPatch), "1.0.1");
    EXPECT_EQ(nextVersion("1.0.0-rc-1.x", Bump::kPatch), "1.0.0");
}

TEST(VersioningTest, NextVersionBumpsAPrereleaseWhenTheBumpIsAboveItsLevel) {
    EXPECT_EQ(nextVersion("1.0.1-rc.1", Bump::kMinor), "1.1.0");
    EXPECT_EQ(nextVersion("1.0.1-rc.1", Bump::kMajor), "2.0.0");
    EXPECT_EQ(nextVersion("1.1.0-rc.1", Bump::kMajor), "2.0.0");
    EXPECT_EQ(nextVersion("1.1.1-rc.1", Bump::kMinor), "1.2.0");
}

TEST(VersioningTest, NextVersionWithoutABumpThrows) {
    EXPECT_THROW(nextVersion("1.0.0", Bump::kNone), std::invalid_argument);
    EXPECT_THROW(nextVersion("1.0.0-rc.1", Bump::kNone), std::invalid_argument);
}

TEST(VersioningTest, ReleaseCommitMessageNamesTheVersionTagAsWritten) {
    EXPECT_EQ(releaseCommitMessage("0.2.0"), "chore(release): v0.2.0");
    EXPECT_EQ(releaseCommitMessage("1.0.0-rc.1+build.5"), "chore(release): v1.0.0-rc.1+build.5");
}

TEST(VersioningTest, ReleaseCommitMessageIsAConventionalCommitThatAsksForNoBump) {
    EXPECT_EQ(bumpOf(releaseCommitMessage("0.2.0")), Bump::kNone);
}

TEST(VersioningTest, VersionTagPrefixesTheVersionAsWritten) {
    EXPECT_EQ(versionTag("1.2.0"), "v1.2.0");
    EXPECT_EQ(versionTag("1.0.0-rc.1+build.5"), "v1.0.0-rc.1+build.5");
}

}  // namespace
}  // namespace notch
