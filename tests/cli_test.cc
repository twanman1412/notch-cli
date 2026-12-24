#include "notch/cli.h"

#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "notch/version.h"
#include "test_support.h"

namespace notch {
namespace {

constexpr std::string_view kUsageLine = "Usage: notch [--help] [--version] [-f|--file <path>] <subcommand>\n";

constexpr std::string_view kInvalidProjectFile = "[project\nname = 1\n";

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

TEST(CliTest, VersionFlagPrintsTheVersion) {
    const Result result = runNotch({"--version"});

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_EQ(result.out, "notch " + std::string(kVersion) + "\n");
    EXPECT_EQ(result.err, "");
}

TEST(CliTest, HelpFlagPrintsUsage) {
    const Result result = runNotch({"--help"});

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_TRUE(result.out.starts_with(kUsageLine));
}

TEST(CliTest, UsageListsTheProjectSubcommand) {
    const Result result = runNotch({"--help"});

    EXPECT_NE(result.out.find("\n  project"), std::string::npos);
}

TEST(CliTest, UsageListsTheVersionSubcommand) {
    const Result result = runNotch({"--help"});

    EXPECT_TRUE(result.out.ends_with(
            "\n  version [--dry-run] [--release]\n"
            "                      bump the Version from Conventional Commits;\n"
            "                      --release also commits and tags it\n"))
            << result.out;
}

TEST(CliTest, NoArgumentsPrintsUsage) {
    const Result result = runNotch({});

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_TRUE(result.out.starts_with(kUsageLine));
}

TEST(CliTest, UnknownOptionFailsWithAUsageError) {
    const Result result = runNotch({"--frobnicate"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(result.err.starts_with("notch: unknown option or command '--frobnicate'"));
}

TEST(CliTest, UnknownSubcommandFailsWithAUsageError) {
    const Result result = runNotch({"frobnicate"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(result.err.starts_with("notch: unknown option or command 'frobnicate'"));
}

TEST(CliTest, UnknownOptionAfterFileFailsWithAUsageError) {
    const Result result = runNotch({"--file", "a.toml", "--frobnicate"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(result.err.starts_with("notch: unknown option or command '--frobnicate'"));
}

TEST(CliTest, FileWithoutAPathFailsWithAUsageError) {
    const Result result = runNotch({"--file"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(result.err.starts_with("notch: --file needs a path\n\nUsage: notch"));
}

TEST(CliTest, ShortFileWithoutAPathFailsWithAUsageError) {
    const Result result = runNotch({"-f"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(result.err.starts_with("notch: --file needs a path\n\nUsage: notch"));
}

TEST(CliTest, FileGivenTwiceFailsWithAUsageError) {
    const Result result = runNotch({"-f", "a.toml", "-f", "b.toml", "project"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(result.err.starts_with("notch: --file given more than once\n\nUsage: notch"));
}

TEST(CliTest, LongAndShortFileTogetherFailWithAUsageError) {
    const Result result = runNotch({"--file", "a.toml", "-f", "b.toml", "project"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_TRUE(result.err.starts_with("notch: --file given more than once\n"));
}

TEST(CliTest, ProjectWithAnExtraArgumentFailsWithAUsageError) {
    const Result result = runNotch({"project", "extra"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(result.err.starts_with("notch: "));
    EXPECT_NE(result.err.find("Usage: notch"), std::string::npos);
}

TEST(CliTest, VersionWithAnUnknownArgumentFailsWithAUsageError) {
    for (const std::string_view argument : {"extra", "", "--help", "--dry-run=yes", "--release=yes"}) {
        const Result result = runNotch({"version", argument});

        EXPECT_EQ(result.exit_code, kExitUsage) << argument;
        EXPECT_EQ(result.out, "") << argument;
        EXPECT_TRUE(result.err.starts_with("notch: version takes only --dry-run and --release, got '" + std::string(argument) + "'\n\nUsage: notch")) << result.err;
    }
}

TEST(CliTest, VersionWithAnArgumentAfterDryRunNamesThatArgument) {
    const Result result = runNotch({"version", "--dry-run", "extra"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(result.err.starts_with("notch: version takes only --dry-run and --release, got 'extra'\n\nUsage: notch")) << result.err;
}

TEST(CliTest, VersionWithDryRunTwiceFailsWithAUsageError) {
    const Result result = runNotch({"version", "--dry-run", "--dry-run"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(result.err.starts_with("notch: version takes only --dry-run and --release, got '--dry-run'\n\nUsage: notch")) << result.err;
}

TEST(CliTest, VersionWithAnArgumentAfterReleaseNamesThatArgument) {
    const Result result = runNotch({"version", "--release", "extra"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(result.err.starts_with("notch: version takes only --dry-run and --release, got 'extra'\n\nUsage: notch")) << result.err;
}

TEST(CliTest, VersionWithReleaseTwiceFailsWithAUsageError) {
    const std::vector<std::vector<std::string_view>> command_lines = {
            {"version", "--release", "--release"},
            {"version", "--release", "--dry-run", "--release"},
    };

    for (const std::vector<std::string_view> &command_line : command_lines) {
        const Result result = runNotch(command_line);

        EXPECT_EQ(result.exit_code, kExitUsage);
        EXPECT_EQ(result.out, "");
        EXPECT_TRUE(result.err.starts_with("notch: version takes only --dry-run and --release, got '--release'\n\nUsage: notch")) << result.err;
    }
}

// Accepted flags get as far as loading the Project, which fails here.
TEST(CliTest, VersionAcceptsDryRunAndReleaseInAnyOrder) {
    const TempDir dir;
    const std::string file = dir.write("notch.toml", kInvalidProjectFile).string();
    const std::vector<std::vector<std::string_view>> command_lines = {
            {"--file", file, "version", "--dry-run"},
            {"--file", file, "version", "--release"},
            {"--file", file, "version", "--dry-run", "--release"},
            {"--file", file, "version", "--release", "--dry-run"},
    };

    for (const std::vector<std::string_view> &command_line : command_lines) {
        const Result result = runNotch(command_line);

        EXPECT_EQ(result.exit_code, kExitProject) << result.err;
        EXPECT_EQ(result.out, "");
        EXPECT_TRUE(result.err.starts_with(file + ":1:")) << result.err;
    }
}

TEST(CliTest, VersionChecksItsArgumentsBeforeLoadingTheProject) {
    const TempDir dir;
    const std::string file = dir.write("notch.toml", kInvalidProjectFile).string();

    const Result result = runNotch({"--file", file, "version", "extra"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_TRUE(result.err.starts_with("notch: version takes only --dry-run and --release, got 'extra'\n")) << result.err;
}

TEST(CliTest, VersionWithAnInvalidProjectFilePrintsItsDiagnostics) {
    const TempDir dir;
    const std::string file = dir.write("notch.toml", kInvalidProjectFile).string();

    const Result result = runNotch({"--file", file, "version"});

    EXPECT_EQ(result.exit_code, kExitProject);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(result.err.starts_with(file + ":1:")) << result.err;
}

TEST(CliTest, HelpDoesNotLoadAnInvalidProjectFile) {
    const TempDir dir;
    dir.write("notch.toml", kInvalidProjectFile);
    const ScopedCurrentPath cwd(dir.path());

    const Result result = runNotch({"--help"});

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_TRUE(result.out.starts_with(kUsageLine));
    EXPECT_EQ(result.err, "");
}

TEST(CliTest, VersionDoesNotLoadAnInvalidProjectFile) {
    const TempDir dir;
    dir.write("notch.toml", kInvalidProjectFile);
    const ScopedCurrentPath cwd(dir.path());

    const Result result = runNotch({"--version"});

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_EQ(result.out, "notch " + std::string(kVersion) + "\n");
    EXPECT_EQ(result.err, "");
}

TEST(CliTest, HelpAfterFileActsWithoutLoadingTheFile) {
    const TempDir dir;
    const auto file = dir.write("notch.toml", kInvalidProjectFile);

    const Result result = runNotch({"--file", file.string(), "--help"});

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_TRUE(result.out.starts_with(kUsageLine));
    EXPECT_EQ(result.err, "");
}

TEST(CliTest, ProjectWithNoProjectFileFoundFails) {
    const TempDir dir;
    dir.mkdir(".git");
    const ScopedCurrentPath cwd(dir.path());

    const Result result = runNotch({"project"});

    EXPECT_EQ(result.exit_code, kExitProject);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "notch: no notch.toml found in " + dir.path().string() + " or its parents\n");
}

}  // namespace
}  // namespace notch
