// End-to-end tests of `notch run`: in process through run, and through the
// notch binary, started by a Shell with its stdio redirected into files.

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "notch/cli.h"
#include "notch/process.h"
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

// The whole content of file, or empty when it can't be read.
std::string readFile(const std::filesystem::path &file) {
    std::ifstream stream(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

// A notch.toml for the demo Project with the given [targets.*] tables.
std::string projectFile(std::string_view targets) {
    return "[project]\nname = \"demo\"\nversion = \"1.0.0\"\n" + std::string(targets);
}

// A Step for either Shell that records the arguments it gets in file, in the
// folder it runs in. It holds double quotes, so write it in a TOML literal
// string.
std::string recordStep(std::string_view file) {
    return "\"" + std::string(PRINT_ARGUMENTS_BINARY) + "\" " + std::string(file);
}

// The arguments that a recordStep wrote to file. Empty when it got none, and
// also when file doesn't exist.
std::vector<std::string> recordedArguments(const std::filesystem::path &file) {
    const std::string content = readFile(file);

    std::vector<std::string> arguments;
    std::size_t start = 0;
    while (start < content.size()) {
        const std::size_t end = content.find('\0', start);
        if (end == std::string::npos) {
            ADD_FAILURE() << file << " doesn't end in a NUL byte";
            break;
        }

        arguments.push_back(content.substr(start, end - start));
        start = end + 1;
    }

    return arguments;
}

// Each test gets a Project folder in a TempDir. The binary tests run the
// notch binary through the Shell there, with stdout and stderr redirected
// into out.txt and err.txt.
class RunEndToEndTest : public ::testing::Test {
protected:
    // True when the Shell is cmd.exe, so sh syntax can't be used.
    static bool shellIsCmd() { return findShell().kind == ShellKind::kCmd; }

    // Writes the Project file with the given [targets.*] tables.
    void writeProject(std::string_view targets) const { dir_.write("notch.toml", projectFile(targets)); }

    // Runs `<before>"<notch>" <args> > out.txt 2> err.txt` in the Project
    // folder and returns notch's exit code.
    int runBinary(const std::string &args, const std::string &before = "") const {
        const std::string step =
                before + "\"" + std::string(NOTCH_BINARY) + "\" " + args + " > out.txt 2> err.txt";
        const StepResult result = runStep(findShell(), step, dir_.path(), {});
        EXPECT_EQ(result.end, StepResult::End::kExited);

        return result.code;
    }

    std::string out() const { return readFile(dir_.path() / "out.txt"); }
    // notch writes stderr in text mode, which ends lines with \r\n on Windows.
    std::string err() const {
        std::string text = readFile(dir_.path() / "err.txt");
        std::erase(text, '\r');
        return text;
    }

    TempDir dir_;
};

// In process

TEST_F(RunEndToEndTest, FileRunsTheTargetInThatFilesFolder) {
    dir_.mkdir(".git");
    dir_.write("other/notch.toml", projectFile("[targets.a]\ncommand = \"echo ran > marker.txt\"\n"));
    const ScopedCurrentPath current(dir_.path());

    const Result result = runNotch({"-f", "other/notch.toml", "run", "a"});

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_TRUE(std::filesystem::exists(dir_.path() / "other" / "marker.txt"));
    EXPECT_FALSE(std::filesystem::exists(dir_.path() / "marker.txt"));
}

TEST_F(RunEndToEndTest, AStepWithoutCwdRunsInTheProjectRootWhenStartedInASubfolder) {
    writeProject("[targets.t]\ncommand = \"echo ran > marker.txt\"\n");
    const std::filesystem::path sub = dir_.mkdir("src");
    const ScopedCurrentPath current(sub);

    const Result result = runNotch({"run", "t"});

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_TRUE(std::filesystem::exists(dir_.path() / "marker.txt"));
    EXPECT_FALSE(std::filesystem::exists(sub / "marker.txt"));
}

TEST_F(RunEndToEndTest, StepsRunInTheRootOrTheTargetsCwdWhenStartedInASubfolder) {
    // pwd prints MSYS paths under sh.exe, so Windows checks only where the
    // Steps wrote.
#ifdef _WIN32
    const std::string step = "echo ran > here.txt";
#else
    const std::string step = "pwd > here.txt";
#endif

    dir_.mkdir("sub");
    const std::string root_target = "[targets.root]\ncommand = \"" + step + "\"\n";
    writeProject(root_target + "[targets.sub]\ncommand = \"" + step + "\"\ncwd = \"sub\"\n");
    const std::filesystem::path src = dir_.mkdir("src");
    const ScopedCurrentPath current(src);

    const Result result = runNotch({"run", "root", "sub"});

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_TRUE(std::filesystem::exists(dir_.path() / "here.txt"));
    EXPECT_TRUE(std::filesystem::exists(dir_.path() / "sub" / "here.txt"));
    EXPECT_FALSE(std::filesystem::exists(src / "here.txt"));
#ifndef _WIN32
    EXPECT_EQ(readFile(dir_.path() / "here.txt"), dir_.path().string() + "\n");
    EXPECT_EQ(readFile(dir_.path() / "sub" / "here.txt"), (dir_.path() / "sub").string() + "\n");
#endif
}

TEST_F(RunEndToEndTest, ASuccessfulRunWritesNothingToOutAndOnlyEchoLinesToErr) {
    writeProject(
            "[targets.a]\ncommand = \"echo a > a.txt\"\n"
            "[targets.b]\ncommand = [\"echo b > b.txt\", \"echo c > c.txt\"]\n"
            "depends_on = [\"a\"]\n");
    const ScopedCurrentPath current(dir_.path());

    const Result result = runNotch({"run", "b"});

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "> a: echo a > a.txt\n> b: echo b > b.txt\n> b: echo c > c.txt\n");
}

// Target arguments through sh, in process

TEST_F(RunEndToEndTest, TargetArgumentsReachTheStepInOrder) {
    if (shellIsCmd()) GTEST_SKIP() << "tests the sh Shell";

    writeProject("[targets.t]\ncommand = '" + recordStep("args.bin") + "'\n");
    const ScopedCurrentPath current(dir_.path());

    const Result one = runNotch({"run", "t", "--", "only"});

    EXPECT_EQ(one.exit_code, kExitOk) << one.err;
    EXPECT_EQ(recordedArguments(dir_.path() / "args.bin"), (std::vector<std::string>{"only"}));

    const Result several = runNotch({"run", "t", "--", "c", "a", "b"});

    EXPECT_EQ(several.exit_code, kExitOk) << several.err;
    EXPECT_EQ(recordedArguments(dir_.path() / "args.bin"), (std::vector<std::string>{"c", "a", "b"}));
}

TEST_F(RunEndToEndTest, TargetArgumentsArriveUnchangedThroughSh) {
    if (shellIsCmd()) GTEST_SKIP() << "tests the sh Shell";

    writeProject("[targets.t]\ncommand = '" + recordStep("args.bin") + "'\n");
    const ScopedCurrentPath current(dir_.path());
    const std::vector<std::string> arguments = {"", "a b", "it's", "\"", "$HOME", "*", ";", "\\", "one\ntwo", "--help", "--"};
    std::vector<std::string_view> command_line = {"run", "t", "--"};
    command_line.insert(command_line.end(), arguments.begin(), arguments.end());

    const Result result = runNotch(command_line);

    EXPECT_EQ(result.exit_code, kExitOk) << result.err;
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(recordedArguments(dir_.path() / "args.bin"), arguments);
}

TEST_F(RunEndToEndTest, OnlyTheNamedTargetsLastStepGetsTheArguments) {
    if (shellIsCmd()) GTEST_SKIP() << "tests the sh Shell";

    writeProject(
            "[targets.dep]\ncommand = '" + recordStep("dep.bin") + "'\n" +
            "[targets.t]\ncommand = ['" + recordStep("first.bin") + "', '" + recordStep("last.bin") + "']\n" +
            "depends_on = [\"dep\"]\n");
    const ScopedCurrentPath current(dir_.path());

    const Result result = runNotch({"run", "t", "--", "a b", "c"});

    EXPECT_EQ(result.exit_code, kExitOk) << result.err;
    EXPECT_TRUE(std::filesystem::exists(dir_.path() / "dep.bin"));
    EXPECT_EQ(recordedArguments(dir_.path() / "dep.bin"), std::vector<std::string>{});
    EXPECT_TRUE(std::filesystem::exists(dir_.path() / "first.bin"));
    EXPECT_EQ(recordedArguments(dir_.path() / "first.bin"), std::vector<std::string>{});
    EXPECT_EQ(recordedArguments(dir_.path() / "last.bin"), (std::vector<std::string>{"a b", "c"}));
}

TEST_F(RunEndToEndTest, AStepEndingInALineBreakGetsTheArgumentsOnItsOwnLine) {
    if (shellIsCmd()) GTEST_SKIP() << "tests the sh Shell";

    writeProject("[targets.t]\ncommand = '''\n" + recordStep("args.bin") + "\n'''\n");
    const ScopedCurrentPath current(dir_.path());

    const Result result = runNotch({"run", "t", "--", "a b", "c"});

    EXPECT_EQ(result.exit_code, kExitOk) << result.err;
    EXPECT_EQ(result.err, "> t: " + recordStep("args.bin") + " 'a b' c\n");
    EXPECT_EQ(recordedArguments(dir_.path() / "args.bin"), (std::vector<std::string>{"a b", "c"}));
}

TEST_F(RunEndToEndTest, TheEchoShowsTheArgumentsQuotedForSh) {
    if (shellIsCmd()) GTEST_SKIP() << "tests the sh Shell";

    writeProject("[targets.t]\ncommand = '" + recordStep("args.bin") + "'\n");
    const ScopedCurrentPath current(dir_.path());

    const std::string expected = "> t: " + recordStep("args.bin") + R"( --a=1 'a b' 'it'\''s' '')" + "\n";

    const Result result = runNotch({"run", "t", "--", "--a=1", "a b", "it's", ""});

    EXPECT_EQ(result.exit_code, kExitOk) << result.err;
    EXPECT_EQ(result.err, expected);
}

TEST_F(RunEndToEndTest, ALastStepThatFailsWithArgumentsExits1WithTheFailureLine) {
    if (shellIsCmd()) GTEST_SKIP() << "uses sh syntax";

    writeProject("[targets.t]\ncommand = [\"echo first > first.txt\", \"test a =\"]\n");
    const ScopedCurrentPath current(dir_.path());

    const Result result = runNotch({"run", "t", "--", "b"});

    EXPECT_EQ(result.exit_code, kExitTargetFailed);
    EXPECT_EQ(result.err,
              "> t: echo first > first.txt\n"
              "> t: test a = b\n"
              "notch: target 't' failed: step 2 exited with 1\n");
}

#ifdef _WIN32
// Target arguments through cmd.exe, in process. An empty folder as the PATH
// hides any sh.exe, so the Shell is cmd.exe.

TEST_F(RunEndToEndTest, TargetArgumentsArriveUnchangedThroughCmd) {
    writeProject("[targets.t]\ncommand = '" + recordStep("args.bin") + "'\n");
    const ScopedEnvironmentVariable path("PATH", dir_.mkdir("empty").string());
    const ScopedCurrentPath current(dir_.path());
    ASSERT_TRUE(shellIsCmd());
    const std::vector<std::string> arguments = {"a b", "a&b", R"(C:\my dir\)", ""};
    std::vector<std::string_view> command_line = {"run", "t", "--"};
    command_line.insert(command_line.end(), arguments.begin(), arguments.end());

    const Result result = runNotch(command_line);

    EXPECT_EQ(result.exit_code, kExitOk) << result.err;
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(recordedArguments(dir_.path() / "args.bin"), arguments);
}

TEST_F(RunEndToEndTest, AnArgumentCmdCannotPassIsAUsageErrorAndNothingRuns) {
    writeProject(
            "[targets.dep]\ncommand = \"echo ran > marker.txt\"\n"
            "[targets.t]\ncommand = '" +
            recordStep("args.bin") + "'\ndepends_on = [\"dep\"]\n");
    const ScopedEnvironmentVariable path("PATH", dir_.mkdir("empty").string());
    const ScopedCurrentPath current(dir_.path());
    ASSERT_TRUE(shellIsCmd());
    const std::vector<std::string> arguments = {"a\"b", "100%", "a\rb", "a\nb"};

    for (const std::string &argument : arguments) {
        const Result result = runNotch({"run", "t", "--", "fine", argument});

        EXPECT_EQ(result.exit_code, kExitUsage) << argument;
        EXPECT_EQ(result.out, "") << argument;
        EXPECT_EQ(result.err, "notch: cmd.exe cannot pass the argument '" + argument + "': it contains '\"', '%' or a line break\n");
        EXPECT_FALSE(std::filesystem::exists(dir_.path() / "marker.txt")) << argument;
        EXPECT_FALSE(std::filesystem::exists(dir_.path() / "args.bin")) << argument;
    }
}
#endif

// Through the binary

TEST_F(RunEndToEndTest, AStepReadsNotchsStdin) {
    if (shellIsCmd()) GTEST_SKIP() << "uses sh syntax";

    writeProject("[targets.cat-target]\ncommand = \"cat\"\n");

    const int code = runBinary("run cat-target", "echo hi | ");

    EXPECT_EQ(code, kExitOk);
    EXPECT_EQ(out(), "hi\n");
}

TEST_F(RunEndToEndTest, StepOutputGoesToStdoutInOrderAndEchoLinesOnlyToStderr) {
    if (shellIsCmd()) GTEST_SKIP() << "uses sh syntax";

    writeProject("[targets.t]\ncommand = [\"echo 1\", \"echo 2\"]\n");

    const int code = runBinary("run t");

    EXPECT_EQ(code, kExitOk);
    EXPECT_EQ(out(), "1\n2\n");
    EXPECT_EQ(err(), "> t: echo 1\n> t: echo 2\n");
}

TEST_F(RunEndToEndTest, AStepUsingShSyntaxWorks) {
    if (shellIsCmd()) GTEST_SKIP() << "uses sh syntax";

    writeProject("[targets.t]\ncommand = 'test -n \"a\" && echo ok'\n");

    const int code = runBinary("run t");

    EXPECT_EQ(code, kExitOk);
    EXPECT_EQ(out(), "ok\n");
}

TEST_F(RunEndToEndTest, TheTargetsEnvReplacesAnInheritedVariable) {
    if (shellIsCmd()) GTEST_SKIP() << "uses sh syntax";

    writeProject("[targets.t]\ncommand = 'printf %s \"$NOTCH_T\"'\nenv = { NOTCH_T = \"x\" }\n");

    const int code = runBinary("run t", "NOTCH_T=y ");

    EXPECT_EQ(code, kExitOk);
    EXPECT_EQ(out(), "x");
}

TEST_F(RunEndToEndTest, AFailingStepStopsTheRunAndExits1) {
    if (shellIsCmd()) GTEST_SKIP() << "uses sh syntax";

    writeProject("[targets.t]\ncommand = [\"exit 3\", \"echo never\"]\n");

    const int code = runBinary("run t");

    EXPECT_EQ(code, kExitTargetFailed);
    EXPECT_EQ(out(), "");
    EXPECT_EQ(err(), "> t: exit 3\nnotch: target 't' failed: step 1 exited with 3\n");
}

TEST_F(RunEndToEndTest, AnUnknownTargetExits2) {
    if (shellIsCmd()) GTEST_SKIP() << "uses sh syntax";

    writeProject("[targets.t]\ncommand = \"echo never\"\n");

    const int code = runBinary("run nope");

    EXPECT_EQ(code, kExitUsage);
    EXPECT_EQ(out(), "");
    EXPECT_EQ(err(), "notch: unknown target 'nope'\n");
}

TEST_F(RunEndToEndTest, AStepKilledBySigtermExits1NamingTheSignal) {
#ifdef _WIN32
    GTEST_SKIP() << "signals are Unix only";
#else
    writeProject("[targets.t]\ncommand = [\"kill -TERM $$\", \"echo never\"]\n");

    const int code = runBinary("run t");

    EXPECT_EQ(code, kExitTargetFailed);
    EXPECT_EQ(out(), "");
    EXPECT_EQ(err(), "> t: kill -TERM $$\nnotch: target 't' failed: step 1 was killed by signal 15\n");
#endif
}

TEST_F(RunEndToEndTest, AStepKilledBySigintStopsTheRun) {
    if (shellIsCmd()) GTEST_SKIP() << "uses sh syntax";

    writeProject(
            "[targets.t]\ncommand = [\"kill -INT $$\", \"echo never\"]\n"
            "[targets.u]\ncommand = \"echo never\"\n");

    const int code = runBinary("run t u");

    EXPECT_EQ(out(), "");
#ifdef _WIN32
    // sh.exe's SIGINT is not an interrupt to Windows (spec 0002, Decisions).
    EXPECT_EQ(code, kExitTargetFailed);
    const std::string expected = "> t: kill -INT $$\nnotch: target 't' failed: step 1 ";
    EXPECT_EQ(err().substr(0, expected.size()), expected);
    EXPECT_EQ(err().find("notch: interrupted"), std::string::npos);
#else
    EXPECT_EQ(code, kExitInterrupted);
    EXPECT_EQ(err(), "> t: kill -INT $$\nnotch: interrupted\n");
#endif
}

}  // namespace
}  // namespace notch
