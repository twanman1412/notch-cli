#include "notch/project_rules.h"

#include <filesystem>
#include <optional>
#include <string_view>

#include <gtest/gtest.h>

namespace notch {
namespace {

TEST(ProjectRulesTest, ProjectNameAcceptsLowercaseLettersDigitsDashAndUnderscore) {
    for (const std::string_view name : {"notch", "a", "0", "my_notch-2"}) {
        EXPECT_TRUE(isValidProjectName(name)) << name;
    }
}

TEST(ProjectRulesTest, ProjectNameRejectsUppercaseLetters) {
    EXPECT_FALSE(isValidProjectName("Notch"));
}

TEST(ProjectRulesTest, ProjectNameRejectsALeadingDashOrUnderscore) {
    EXPECT_FALSE(isValidProjectName("-notch"));
    EXPECT_FALSE(isValidProjectName("_notch"));
}

TEST(ProjectRulesTest, ProjectNameRejectsSpacesAndColons) {
    EXPECT_FALSE(isValidProjectName("my notch"));
    EXPECT_FALSE(isValidProjectName("a:b"));
}

TEST(ProjectRulesTest, ProjectNameRejectsTheEmptyName) {
    EXPECT_FALSE(isValidProjectName(""));
}

TEST(ProjectRulesTest, TargetNameAcceptsLowercaseLettersDigitsDashUnderscoreAndColon) {
    for (const std::string_view name : {"a", "0", "test:unit", "build_debug-2"}) {
        EXPECT_TRUE(isValidTargetName(name)) << name;
    }
}

TEST(ProjectRulesTest, TargetNameRejectsUppercaseLetters) {
    EXPECT_FALSE(isValidTargetName("Build"));
}

TEST(ProjectRulesTest, TargetNameRejectsALeadingColonDashOrUnderscore) {
    EXPECT_FALSE(isValidTargetName(":test"));
    EXPECT_FALSE(isValidTargetName("-x"));
    EXPECT_FALSE(isValidTargetName("_x"));
}

TEST(ProjectRulesTest, TargetNameRejectsOtherPunctuation) {
    EXPECT_FALSE(isValidTargetName("a.b"));
    EXPECT_FALSE(isValidTargetName("a b"));
}

TEST(ProjectRulesTest, TargetNameRejectsTheEmptyName) {
    EXPECT_FALSE(isValidTargetName(""));
}

TEST(ProjectRulesTest, VersionAcceptsMajorMinorPatch) {
    EXPECT_TRUE(isValidVersion("0.0.0"));
    EXPECT_TRUE(isValidVersion("1.2.3"));
    EXPECT_TRUE(isValidVersion("10.20.30"));
}

TEST(ProjectRulesTest, VersionAcceptsAPreRelease) {
    for (const std::string_view version : {"1.0.0-rc.1", "1.0.0-alpha", "1.0.0-0", "1.0.0-x-y.0a", "1.0.0--"}) {
        EXPECT_TRUE(isValidVersion(version)) << version;
    }
}

TEST(ProjectRulesTest, VersionAcceptsBuildMetadata) {
    EXPECT_TRUE(isValidVersion("1.0.0+build.5"));
    EXPECT_TRUE(isValidVersion("1.0.0+001"));
}

TEST(ProjectRulesTest, VersionAcceptsAPreReleaseWithBuildMetadata) {
    EXPECT_TRUE(isValidVersion("1.0.0-alpha.1+001"));
}

TEST(ProjectRulesTest, VersionRejectsALeadingV) {
    EXPECT_FALSE(isValidVersion("v1.0.0"));
}

TEST(ProjectRulesTest, VersionRejectsMissingOrExtraCoreNumbers) {
    for (const std::string_view version : {"1", "1.0", "1.0.", "1..0", "1.0.0.0"}) {
        EXPECT_FALSE(isValidVersion(version)) << version;
    }
}

TEST(ProjectRulesTest, VersionRejectsALeadingZeroInACoreNumber) {
    for (const std::string_view version : {"01.0.0", "1.00.0", "1.0.01"}) {
        EXPECT_FALSE(isValidVersion(version)) << version;
    }
}

TEST(ProjectRulesTest, VersionRejectsNonDigitsInACoreNumber) {
    EXPECT_FALSE(isValidVersion("1.a.0"));
    EXPECT_FALSE(isValidVersion(" 1.0.0"));
}

TEST(ProjectRulesTest, VersionRejectsAnEmptyPreReleaseOrBuild) {
    EXPECT_FALSE(isValidVersion("1.0.0-"));
    EXPECT_FALSE(isValidVersion("1.0.0+"));
    EXPECT_FALSE(isValidVersion("1.0.0-+build"));
}

TEST(ProjectRulesTest, VersionRejectsAnEmptyIdentifier) {
    for (const std::string_view version : {"1.0.0-a..b", "1.0.0-a.", "1.0.0-.a", "1.0.0+a..b", "1.0.0+a."}) {
        EXPECT_FALSE(isValidVersion(version)) << version;
    }
}

TEST(ProjectRulesTest, VersionRejectsANumericPreReleaseIdentifierWithALeadingZero) {
    EXPECT_FALSE(isValidVersion("1.0.0-01"));
    EXPECT_FALSE(isValidVersion("1.0.0-rc.01"));
}

TEST(ProjectRulesTest, VersionRejectsInvalidCharactersInPreReleaseOrBuild) {
    for (const std::string_view version : {"1.0.0-rc_1", "1.0.0+b_1", "1.0.0+a+b", "1.0.0-rc 1"}) {
        EXPECT_FALSE(isValidVersion(version)) << version;
    }
}

TEST(ProjectRulesTest, VersionRejectsTheEmptyString) {
    EXPECT_FALSE(isValidVersion(""));
}

TEST(ProjectRulesTest, EnvNameAcceptsLettersDigitsAndUnderscore) {
    for (const std::string_view name : {"_A1", "GTEST_COLOR", "a", "_"}) {
        EXPECT_TRUE(isValidEnvName(name)) << name;
    }
}

TEST(ProjectRulesTest, EnvNameRejectsALeadingDigit) {
    EXPECT_FALSE(isValidEnvName("1X"));
}

TEST(ProjectRulesTest, EnvNameRejectsOtherCharacters) {
    EXPECT_FALSE(isValidEnvName("A-B"));
    EXPECT_FALSE(isValidEnvName("A=B"));
}

TEST(ProjectRulesTest, EnvNameRejectsTheEmptyName) {
    EXPECT_FALSE(isValidEnvName(""));
}

TEST(ProjectRulesTest, BlankStepIsEmptyOrOnlyWhitespace) {
    for (const std::string_view step : {"", "   ", "\t\n", "\r\v\f"}) {
        EXPECT_TRUE(isBlankStep(step));
    }
}

TEST(ProjectRulesTest, StepWithANonWhitespaceCharacterIsNotBlank) {
    EXPECT_FALSE(isBlankStep(" x "));
    EXPECT_FALSE(isBlankStep("make"));
}

TEST(ProjectRulesTest, NormalizeCwdKeepsASimpleRelativePath) {
    EXPECT_EQ(normalizeCwd("build"), std::filesystem::path("build"));
}

TEST(ProjectRulesTest, NormalizeCwdResolvesDotDotInsideTheRoot) {
    EXPECT_EQ(normalizeCwd("tests/../src"), std::filesystem::path("src"));
}

TEST(ProjectRulesTest, NormalizeCwdRemovesDotSegments) {
    EXPECT_EQ(normalizeCwd("./src/./lib"), std::filesystem::path("src/lib"));
}

TEST(ProjectRulesTest, NormalizeCwdStripsATrailingSeparator) {
    EXPECT_EQ(normalizeCwd("src/"), std::filesystem::path("src"));
}

TEST(ProjectRulesTest, NormalizeCwdOfTheRootIsEmpty) {
    for (const std::string_view cwd : {".", "./", "a/..", "a/../"}) {
        const std::optional<std::filesystem::path> normalized = normalizeCwd(cwd);

        ASSERT_TRUE(normalized.has_value()) << cwd;
        EXPECT_TRUE(normalized->empty()) << cwd;
    }
}

TEST(ProjectRulesTest, NormalizeCwdOfAnEmptyPathIsTheRoot) {
    EXPECT_EQ(normalizeCwd(""), std::filesystem::path());
}

TEST(ProjectRulesTest, NormalizeCwdRejectsAnAbsolutePath) {
    EXPECT_EQ(normalizeCwd("/abs"), std::nullopt);
}

TEST(ProjectRulesTest, NormalizeCwdRejectsAPathAboveTheRoot) {
    for (const std::string_view cwd : {"..", "../x", "a/../../b"}) {
        EXPECT_EQ(normalizeCwd(cwd), std::nullopt) << cwd;
    }
}

}  // namespace
}  // namespace notch
