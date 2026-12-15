// Tests of the checks `notch run` makes before it runs anything, through run,
// against real files in temporary folders.

#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "notch/cli.h"
#include "test_support.h"

namespace notch {
namespace {

// A Project whose build Step leaves a marker file in the Project root.
constexpr std::string_view kBuildFile =
        "[project]\nname = \"demo\"\nversion = \"1.0.0\"\n"
        "[targets.build]\ncommand = \"echo ran > marker.txt\"\n";

constexpr std::string_view kInvalidFile = "[project\nname = 1\n";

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

// Lines of text, without their newlines.
std::vector<std::string> linesOf(const std::string &text) {
    std::vector<std::string> lines;
    std::istringstream stream(text);
    for (std::string line; std::getline(stream, line);) {
        lines.push_back(line);
    }

    return lines;
}

// Arguments

TEST(RunCommandTest, NoTargetNamesIsAUsageErrorEvenWithoutAProjectFile) {
    const TempDir dir;
    dir.mkdir(".git");
    const ScopedCurrentPath current(dir.path());

    const Result result = runNotch({"run"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(result.err.starts_with("notch: run needs at least one target\n\nUsage: notch ")) << result.err;
}

TEST(RunCommandTest, AnOptionAfterRunIsAUsageError) {
    const TempDir dir;
    dir.write("notch.toml", kBuildFile);
    const ScopedCurrentPath current(dir.path());

    const Result result = runNotch({"run", "-x"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(result.err.starts_with("notch: run takes only target names, got '-x'\n\nUsage: notch ")) << result.err;
}

TEST(RunCommandTest, AnOptionAfterATargetNameIsCheckedBeforeTheProjectLoads) {
    const TempDir dir;
    dir.mkdir(".git");
    const ScopedCurrentPath current(dir.path());

    const Result result = runNotch({"run", "build", "--", "nope"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_TRUE(result.err.starts_with("notch: run takes only target names, got '--'\n\n")) << result.err;
    EXPECT_FALSE(std::filesystem::exists(dir.path() / "marker.txt"));
}

// Project

TEST(RunCommandTest, NoProjectFilePrintsTheNotFoundError) {
    const TempDir dir;
    dir.mkdir(".git");
    const ScopedCurrentPath current(dir.path());

    const Result result = runNotch({"run", "build"});

    EXPECT_EQ(result.exit_code, kExitProject);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "notch: no notch.toml found in " + dir.path().string() + " or its parents\n");
}

TEST(RunCommandTest, AnInvalidProjectFilePrintsItsDiagnosticsBeforeTargetNamesAreChecked) {
    const TempDir dir;
    const std::filesystem::path file = dir.write("notch.toml", kInvalidFile);
    const ScopedCurrentPath current(dir.path());

    const Result result = runNotch({"run", "nope"});

    EXPECT_EQ(result.exit_code, kExitProject);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(result.err.starts_with(file.string() + ":")) << result.err;
    EXPECT_EQ(result.err.find("unknown target"), std::string::npos) << result.err;
}

TEST(RunCommandTest, FileLoadsThatProjectFile) {
    const TempDir dir;
    dir.mkdir(".git");
    const std::filesystem::path file = dir.write("other/notch.toml", kInvalidFile);
    const ScopedCurrentPath current(dir.path());

    const Result result = runNotch({"-f", "other/notch.toml", "run", "build"});

    EXPECT_EQ(result.exit_code, kExitProject);
    EXPECT_TRUE(result.err.starts_with(file.string() + ":")) << result.err;
}

// Target names

TEST(RunCommandTest, AnUnknownTargetIsAUsageErrorWithoutUsage) {
    const TempDir dir;
    dir.write("notch.toml", kBuildFile);
    const ScopedCurrentPath current(dir.path());

    const Result result = runNotch({"run", "nope"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "notch: unknown target 'nope'\n");
}

TEST(RunCommandTest, EveryUnknownTargetIsReportedOnceInOrderAndNothingRuns) {
    const TempDir dir;
    dir.write("notch.toml", kBuildFile);
    const ScopedCurrentPath current(dir.path());

    const Result result = runNotch({"run", "nope", "build", "nope", "other"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(linesOf(result.err), (std::vector<std::string>{"notch: unknown target 'nope'", "notch: unknown target 'other'"}));
    EXPECT_FALSE(std::filesystem::exists(dir.path() / "marker.txt"));
}

// Help

TEST(RunCommandTest, HelpListsTheRunSubcommand) {
    const Result result = runNotch({"--help"});

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_NE(result.out.find("\n  run <target>...     run targets and their dependencies\n"), std::string::npos) << result.out;
}

}  // namespace
}  // namespace notch
