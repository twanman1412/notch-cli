// End-to-end tests of `notch project`, through run, against real files in
// temporary folders.

#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <gtest/gtest.h>

#include "notch/cli.h"
#include "notch/project.h"
#include "test_support.h"

namespace notch {
namespace {

// The example file in the spec's Behaviour section.
constexpr std::string_view kExampleFile = R"([project]
name = "notch"
version = "0.1.0"
description = "Project-agnostic project manager"

[targets.build]
description = "Debug build, warnings as errors"
command = [
    "cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug",
    "cmake --build build/debug",
]

[targets.test]
description = "Run every test"
command = "ctest --test-dir build/debug --output-on-failure"
depends_on = ["build"]

[targets."test:unit"]
command = "ctest --test-dir build/debug -L unit"
cwd = "tests"
env = { GTEST_COLOR = "yes" }
depends_on = ["build"]
)";

constexpr std::string_view kMinimalFile = "[project]\nname = \"demo\"\nversion = \"1.0.0\"\n";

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

// Runs `notch project` in folder.
Result runProjectIn(const std::filesystem::path &folder) {
    const ScopedCurrentPath current(folder);

    return runNotch({"project"});
}

// A minimal valid Project file with this name.
std::string minimalFileNamed(std::string_view name) {
    return "[project]\nname = \"" + std::string(name) + "\"\nversion = \"1.0.0\"\n";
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

// Loads content as notch.toml with `notch project`, expecting it to fail.
// Checks that stdout is empty and the exit code is 3, and returns stderr.
std::string projectErrorFor(std::string_view content) {
    const TempDir dir;
    dir.write("notch.toml", content);

    const Result result = runProjectIn(dir.path());

    EXPECT_EQ(result.exit_code, kExitProject);
    EXPECT_EQ(result.out, "");
    return result.err;
}

// Discovery and --file

TEST(ProjectCommandTest, StartedInTheProjectRootPrintsThatFolderAsRoot) {
    const TempDir dir;
    dir.write("notch.toml", kMinimalFile);

    const Result result = runProjectIn(dir.path());

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_NE(result.out.find("\nroot: " + dir.path().string() + "\n"), std::string::npos);
    EXPECT_EQ(result.err, "");
}

TEST(ProjectCommandTest, StartedTwoFoldersBelowTheProjectRootFindsTheFile) {
    const TempDir dir;
    dir.write("notch.toml", kMinimalFile);
    const std::filesystem::path start = dir.mkdir("a/b");

    const Result result = runProjectIn(start);

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_NE(result.out.find("\nfile: " + (dir.path() / "notch.toml").string() + "\n"), std::string::npos);
}

TEST(ProjectCommandTest, TheChildFolderFileWinsOverTheParentFolderFile) {
    const TempDir dir;
    dir.write("notch.toml", minimalFileNamed("parent"));
    dir.write("child/notch.toml", minimalFileNamed("child"));

    const Result result = runProjectIn(dir.path() / "child");

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_TRUE(result.out.starts_with("name: child\n"));
}

TEST(ProjectCommandTest, AFileNextToGitIsFoundFromASubfolder) {
    const TempDir dir;
    dir.write("notch.toml", kMinimalFile);
    dir.mkdir(".git");
    const std::filesystem::path start = dir.mkdir("src");

    const Result result = runProjectIn(start);

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_NE(result.out.find("\nroot: " + dir.path().string() + "\n"), std::string::npos);
}

TEST(ProjectCommandTest, AFileAboveAGitDirectoryIsNotFound) {
    const TempDir dir;
    dir.write("notch.toml", kMinimalFile);
    dir.mkdir("repo/.git");
    const std::filesystem::path start = dir.mkdir("repo/src");

    const Result result = runProjectIn(start);

    EXPECT_EQ(result.exit_code, kExitProject);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "notch: no notch.toml found in " + start.string() + " or its parents\n");
}

TEST(ProjectCommandTest, AFileAboveAGitFileIsNotFound) {
    const TempDir dir;
    dir.write("notch.toml", kMinimalFile);
    dir.write("repo/.git", "gitdir: ../elsewhere\n");
    const std::filesystem::path start = dir.mkdir("repo/src");

    const Result result = runProjectIn(start);

    EXPECT_EQ(result.exit_code, kExitProject);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "notch: no notch.toml found in " + start.string() + " or its parents\n");
}

TEST(ProjectCommandTest, NoFileUpToTheFilesystemRootFails) {
    const TempDir dir;
    for (std::filesystem::path folder = dir.path();; folder = folder.parent_path()) {
        std::error_code error;
        if (std::filesystem::exists(folder / kProjectFileName, error)) GTEST_SKIP() << folder << " holds a notch.toml";
        if (std::filesystem::exists(folder / ".git", error)) GTEST_SKIP() << folder << " holds a .git";
        if (folder == folder.root_path()) break;
    }

    const Result result = runProjectIn(dir.path());

    EXPECT_EQ(result.exit_code, kExitProject);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "notch: no notch.toml found in " + dir.path().string() + " or its parents\n");
}

TEST(ProjectCommandTest, FileLoadsThatFileInsteadOfTheOneInTheCurrentFolder) {
    const TempDir dir;
    dir.write("notch.toml", minimalFileNamed("current"));
    dir.write("other/notch.toml", minimalFileNamed("other"));
    const ScopedCurrentPath current(dir.path());

    for (const std::string_view option : {"--file", "-f"}) {
        const Result result = runNotch({option, "other/notch.toml", "project"});

        EXPECT_EQ(result.exit_code, kExitOk) << option;
        EXPECT_TRUE(result.out.starts_with("name: other\n")) << option;
        EXPECT_NE(result.out.find("\nroot: " + (dir.path() / "other").string() + "\n"), std::string::npos) << option;
        EXPECT_NE(result.out.find("\nfile: " + (dir.path() / "other" / "notch.toml").string() + "\n"), std::string::npos) << option;
    }
}

TEST(ProjectCommandTest, FileThatDoesNotExistCannotBeRead) {
    const TempDir dir;
    const ScopedCurrentPath current(dir.path());

    const Result result = runNotch({"--file", "missing.toml", "project"});

    EXPECT_EQ(result.exit_code, kExitProject);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(result.err.starts_with("notch: cannot read missing.toml: ")) << result.err;
    EXPECT_EQ(linesOf(result.err).size(), 1u);
}

TEST(ProjectCommandTest, FileWithoutAPathOrGivenTwiceIsAUsageError) {
    EXPECT_EQ(runNotch({"--file"}).exit_code, kExitUsage);
    EXPECT_EQ(runNotch({"-f", "a.toml", "-f", "b.toml", "project"}).exit_code, kExitUsage);
}

TEST(ProjectCommandTest, VersionAndHelpIgnoreAnInvalidProjectFile) {
    const TempDir dir;
    dir.write("notch.toml", kInvalidFile);
    const ScopedCurrentPath current(dir.path());

    EXPECT_EQ(runNotch({"--version"}).exit_code, kExitOk);
    EXPECT_EQ(runNotch({"--help"}).exit_code, kExitOk);
}

// Valid files

TEST(ProjectCommandTest, TheSpecExamplePrintsTheSpecOutput) {
    const TempDir dir;
    dir.write("notch.toml", kExampleFile);
    const std::filesystem::path start = dir.mkdir("src");

    const Result result = runProjectIn(start);

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_EQ(result.out,
              "name: notch\n"
              "version: 0.1.0\n"
              "description: Project-agnostic project manager\n"
              "root: " +
                      dir.path().string() +
                      "\n"
                      "file: " +
                      (dir.path() / "notch.toml").string() +
                      "\n"
                      "\n"
                      "targets:\n"
                      "  build      Debug build, warnings as errors\n"
                      "  test       Run every test\n"
                      "  test:unit\n");
    EXPECT_EQ(result.err, "");
}

TEST(ProjectCommandTest, AMinimalFilePrintsNoDescriptionAndNoTargets) {
    const TempDir dir;
    dir.write("notch.toml", kMinimalFile);

    const Result result = runProjectIn(dir.path());

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_EQ(result.out,
              "name: demo\n"
              "version: 1.0.0\n"
              "root: " +
                      dir.path().string() +
                      "\n"
                      "file: " +
                      (dir.path() / "notch.toml").string() +
                      "\n"
                      "\n"
                      "targets: none\n");
}

TEST(ProjectCommandTest, CommandAsAStringOrAnArrayLoadsAsSteps) {
    const TempDir dir;
    const std::filesystem::path file = dir.write("notch.toml", std::string(kMinimalFile) +
                                                                       "[targets.one]\ncommand = \"make\"\n"
                                                                       "[targets.two]\ncommand = [\"a\", \"b\"]\n");

    const Project project = loadProject(file);
    const Result result = runProjectIn(dir.path());

    EXPECT_EQ(project.targets.at("one").steps, std::vector<std::string>{"make"});
    EXPECT_EQ(project.targets.at("two").steps, (std::vector<std::string>{"a", "b"}));
    EXPECT_EQ(result.exit_code, kExitOk);
}

TEST(ProjectCommandTest, CwdIsNormalizedAndDotMeansTheRoot) {
    const TempDir dir;
    const std::filesystem::path file = dir.write("notch.toml", std::string(kMinimalFile) +
                                                                       "[targets.up]\ncommand = \"x\"\ncwd = \"tests/../src\"\n"
                                                                       "[targets.here]\ncommand = \"x\"\ncwd = \".\"\n");

    const Project project = loadProject(file);
    const Result result = runProjectIn(dir.path());

    EXPECT_EQ(project.targets.at("up").cwd, std::filesystem::path("src"));
    EXPECT_TRUE(project.targets.at("here").cwd.empty());
    EXPECT_EQ(result.exit_code, kExitOk);
}

TEST(ProjectCommandTest, SemVerVersionsAreAccepted) {
    for (const std::string_view version : {"0.0.0", "1.2.3", "1.0.0-rc.1", "1.0.0+build.5"}) {
        const TempDir dir;
        dir.write("notch.toml", "[project]\nname = \"demo\"\nversion = \"" + std::string(version) + "\"\n");

        const Result result = runProjectIn(dir.path());

        EXPECT_EQ(result.exit_code, kExitOk) << version;
        EXPECT_NE(result.out.find("\nversion: " + std::string(version) + "\n"), std::string::npos) << version;
    }
}

TEST(ProjectCommandTest, ValidTargetNamesAreAccepted) {
    const TempDir dir;
    dir.write("notch.toml", std::string(kMinimalFile) +
                                    "[targets.a]\ncommand = \"x\"\n"
                                    "[targets.0]\ncommand = \"x\"\n"
                                    "[targets.\"test:unit\"]\ncommand = \"x\"\n"
                                    "[targets.build_debug-2]\ncommand = \"x\"\n");

    const Result result = runProjectIn(dir.path());

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_TRUE(result.out.ends_with("targets:\n  0\n  a\n  build_debug-2\n  test:unit\n")) << result.out;
}

TEST(ProjectCommandTest, TargetsAreListedInNameOrderWithoutTrailingSpaces) {
    const TempDir dir;
    dir.write("notch.toml", std::string(kMinimalFile) +
                                    "[targets.zeta]\ncommand = \"x\"\ndescription = \"Last\"\n"
                                    "[targets.alpha]\ncommand = \"x\"\n"
                                    "[targets.middle-one]\ncommand = \"x\"\ndescription = \"Middle\"\n");

    const Result result = runProjectIn(dir.path());

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_TRUE(result.out.ends_with(
            "targets:\n"
            "  alpha\n"
            "  middle-one  Middle\n"
            "  zeta        Last\n"))
            << result.out;
    for (const std::string &line : linesOf(result.out)) {
        EXPECT_FALSE(line.ends_with(" ")) << "'" << line << "'";
    }
}

// Invalid files

TEST(ProjectCommandTest, ASyntaxErrorPrintsOneDiagnosticWithItsPosition) {
    const std::string err = projectErrorFor("[project]\nname = \n");

    const std::vector<std::string> lines = linesOf(err);
    ASSERT_EQ(lines.size(), 1u) << err;
    EXPECT_NE(lines[0].find("notch.toml:2:"), std::string::npos) << err;
}

TEST(ProjectCommandTest, AFileWithoutAProjectTableIsRejected) {
    const TempDir dir;
    const std::filesystem::path file = dir.write("notch.toml", "[targets.build]\ncommand = \"make\"\n");

    const Result result = runProjectIn(dir.path());

    EXPECT_EQ(result.exit_code, kExitProject);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, file.string() + ": missing required table [project]\n");
}

TEST(ProjectCommandTest, ATargetWithoutCommandIsRejectedAtItsHeader) {
    const TempDir dir;
    const std::filesystem::path file = dir.write("notch.toml", std::string(kMinimalFile) + "\n[targets.build]\ndescription = \"x\"\n");

    const Result result = runProjectIn(dir.path());

    EXPECT_EQ(result.exit_code, kExitProject);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, file.string() + ":5:1: [targets.build] is missing required key 'command'\n");
}

TEST(ProjectCommandTest, AnInvalidVersionIsRejected) {
    const std::string err = projectErrorFor("[project]\nname = \"demo\"\nversion = \"v1.0.0\"\n");

    EXPECT_TRUE(err.ends_with(":3:11: invalid version 'v1.0.0': expected a SemVer version such as 1.2.0\n")) << err;
}

TEST(ProjectCommandTest, ADependencyCycleIsReportedOnceAtTheFirstTarget) {
    const std::string err = projectErrorFor(std::string(kMinimalFile) +
                                            "[targets.a]\ncommand = \"x\"\ndepends_on = [\"b\"]\n"
                                            "[targets.b]\ncommand = \"x\"\ndepends_on = [\"a\"]\n");

    const std::vector<std::string> lines = linesOf(err);
    ASSERT_EQ(lines.size(), 1u) << err;
    EXPECT_TRUE(lines[0].ends_with(":6:14: dependency cycle: a -> b -> a")) << err;
}

TEST(ProjectCommandTest, TheSpecBrokenFileReportsEveryProblemInLineOrder) {
    const TempDir dir;
    const std::filesystem::path file = dir.write("notch.toml",
                                                 "[project]\n"
                                                 "name = \"notch\"\n"
                                                 "version = \"0.1.0\"\n"
                                                 "description = \"Project-agnostic project manager\"\n"
                                                 "\n"
                                                 "[targets.build]\n"
                                                 "comand = \"make\"\n"
                                                 "\n"
                                                 "[targets.test]\n"
                                                 "description = \"Run every test\"\n"
                                                 "command = \"ctest\"\n"
                                                 "depends_on = [\"bulid\"]\n");

    const Result result = runProjectIn(dir.path());

    EXPECT_EQ(result.exit_code, kExitProject);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err,
              file.string() + ":6:1: [targets.build] is missing required key 'command'\n" +
                      file.string() + ":7:1: unknown key 'comand' in [targets.build]\n" +
                      file.string() + ":12:15: depends_on names unknown target 'bulid'\n");
}

}  // namespace
}  // namespace notch
