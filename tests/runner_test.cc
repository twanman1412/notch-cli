#include "notch/runner.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "notch/cli.h"
#include "notch/process.h"
#include "notch/project.h"
#include "test_support.h"

namespace notch {
namespace {

using Names = std::vector<std::string>;

// The whole content of file, or empty when it can't be read.
std::string readFile(const std::filesystem::path &file) {
    std::ifstream stream(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

// Runs Targets of a Project rooted in a TempDir through the real Shell and
// process layer, and checks what they leave behind.
class RunnerTest : public ::testing::Test {
protected:
    void SetUp() override {
        if (findShell().kind == ShellKind::kCmd) GTEST_SKIP() << "these Steps use sh syntax";

        project_.file = root_.path() / "notch.toml";
        project_.root = root_.path();
        project_.name = "demo";
        project_.version = "1.0.0";
    }

    // Adds a Target with the given Steps, Dependencies, cwd and env.
    void addTarget(const std::string &name, const Names &steps, const Names &depends_on = {},
                   const std::filesystem::path &cwd = {},
                   const std::map<std::string, std::string> &env = {}) {
        project_.targets[name] = Target{name, "", steps, cwd, env, depends_on};
    }

    // Runs targets with the Target arguments args, keeping the log in log_.
    // Returns the exit code.
    int runNamed(const Names &targets, const Names &args = {}) {
        return runTargets(project_, targets, args, findShell(), log_);
    }

    // The content of file inside the Project root.
    std::string read(const std::filesystem::path &file) const { return readFile(root_.path() / file); }

    TempDir root_;
    Project project_;
    std::ostringstream log_;
};

TEST_F(RunnerTest, EverySucceedingStepReturnsOkAndLogsOnlyTheEchoLines) {
    addTarget("t", {"echo 1 >> order.txt", "echo 2 >> order.txt"});

    const int code = runNamed({"t"});

    EXPECT_EQ(code, kExitOk);
    EXPECT_EQ(read("order.txt"), "1\n2\n");
    EXPECT_EQ(log_.str(), "> t: echo 1 >> order.txt\n> t: echo 2 >> order.txt\n");
}

TEST_F(RunnerTest, TargetsRunInRunOrder) {
    addTarget("a", {"echo a >> order.txt"});
    addTarget("b", {"echo b >> order.txt"}, {"a"});
    addTarget("c", {"echo c >> order.txt"}, {"a"});
    addTarget("d", {"echo d >> order.txt"}, {"b", "c"});

    const int code = runNamed({"d"});

    EXPECT_EQ(code, kExitOk);
    EXPECT_EQ(read("order.txt"), "a\nb\nc\nd\n");
}

TEST_F(RunnerTest, ANonZeroExitStopsTheRunAndLogsTheStepAndCode) {
    addTarget("t", {"exit 3", "echo never >> order.txt"});

    const int code = runNamed({"t"});

    EXPECT_EQ(code, kExitTargetFailed);
    EXPECT_FALSE(std::filesystem::exists(root_.path() / "order.txt"));
    EXPECT_EQ(log_.str(), "> t: exit 3\nnotch: target 't' failed: step 1 exited with 3\n");
}

TEST_F(RunnerTest, StepsAreNumberedFromOne) {
    addTarget("t", {"true", "true", "exit 4"});

    const int code = runNamed({"t"});

    EXPECT_EQ(code, kExitTargetFailed);
    EXPECT_EQ(log_.str(), "> t: true\n> t: true\n> t: exit 4\nnotch: target 't' failed: step 3 exited with 4\n");
}

TEST_F(RunnerTest, AStepThatExits130ByItselfIsAnOrdinaryFailure) {
    addTarget("t", {"exit 130"});

    const int code = runNamed({"t"});

    EXPECT_EQ(code, kExitTargetFailed);
    EXPECT_EQ(log_.str(), "> t: exit 130\nnotch: target 't' failed: step 1 exited with 130\n");
}

TEST_F(RunnerTest, AStepKilledByASignalFailsNamingTheSignal) {
#ifdef _WIN32
    GTEST_SKIP() << "signals are Unix only";
#else
    addTarget("t", {"kill -TERM $$", "echo never >> order.txt"});

    const int code = runNamed({"t"});

    EXPECT_EQ(code, kExitTargetFailed);
    EXPECT_FALSE(std::filesystem::exists(root_.path() / "order.txt"));
    EXPECT_EQ(log_.str(), "> t: kill -TERM $$\nnotch: target 't' failed: step 1 was killed by signal 15\n");
#endif
}

TEST_F(RunnerTest, AStepKilledBySigintStopsTheRun) {
    addTarget("a", {"kill -INT $$", "echo never >> order.txt"});
    addTarget("b", {"echo b >> order.txt"});

    const int code = runNamed({"a", "b"});

    EXPECT_FALSE(std::filesystem::exists(root_.path() / "order.txt"));
#ifdef _WIN32
    // sh.exe's SIGINT is not an interrupt to Windows (spec 0002, Decisions).
    EXPECT_EQ(code, kExitTargetFailed);
    const std::string expected = "> a: kill -INT $$\nnotch: target 'a' failed: step 1 ";
    EXPECT_EQ(log_.str().substr(0, expected.size()), expected);
    EXPECT_EQ(log_.str().find("notch: interrupted"), std::string::npos);
#else
    EXPECT_EQ(code, kExitInterrupted);
    EXPECT_EQ(log_.str(), "> a: kill -INT $$\nnotch: interrupted\n");
#endif
}

TEST_F(RunnerTest, AFailingDependencyStopsTheDependantAndEveryLaterTarget) {
    addTarget("a", {"echo a >> order.txt", "exit 1"});
    addTarget("b", {"echo b >> order.txt"}, {"a"});
    addTarget("c", {"echo c >> order.txt"});

    const int code = runNamed({"b", "c"});

    EXPECT_EQ(code, kExitTargetFailed);
    EXPECT_EQ(read("order.txt"), "a\n");
    EXPECT_EQ(log_.str(), "> a: echo a >> order.txt\n> a: exit 1\nnotch: target 'a' failed: step 2 exited with 1\n");
}

TEST_F(RunnerTest, AMissingCwdFailsAfterEarlierTargetsHaveRun) {
    addTarget("a", {"echo a >> order.txt"});
    addTarget("b", {"echo b >> order.txt"}, {"a"}, "missing");

    const int code = runNamed({"b"});

    EXPECT_EQ(code, kExitTargetFailed);
    EXPECT_EQ(read("order.txt"), "a\n");
    const std::string log = log_.str();
    const std::string expected =
            "> a: echo a >> order.txt\n> b: echo b >> order.txt\n"
            "notch: target 'b' failed: cannot run step 1: ";
    EXPECT_EQ(log.substr(0, expected.size()), expected);
    EXPECT_NE(log.find("missing"), std::string::npos);
    EXPECT_EQ(log.back(), '\n');
}

TEST_F(RunnerTest, ACwdCreatedByAnEarlierTargetsStepWorks) {
    addTarget("a", {"mkdir sub"});
    addTarget("b", {"echo ran > here.txt"}, {"a"}, "sub");

    const int code = runNamed({"b"});

    EXPECT_EQ(code, kExitOk);
    EXPECT_TRUE(std::filesystem::exists(root_.path() / "sub" / "here.txt"));
    EXPECT_FALSE(std::filesystem::exists(root_.path() / "here.txt"));
}

TEST_F(RunnerTest, AStepWithoutCwdRunsInTheProjectRoot) {
    addTarget("t", {"echo ran > here.txt"});

    const int code = runNamed({"t"});

    EXPECT_EQ(code, kExitOk);
    EXPECT_TRUE(std::filesystem::exists(root_.path() / "here.txt"));
}

TEST_F(RunnerTest, TheTargetsEnvReachesItsSteps) {
    addTarget("t", {"printf %s \"$NOTCH_T\" > env.txt"}, {}, {}, {{"NOTCH_T", "x"}});

    const int code = runNamed({"t"});

    EXPECT_EQ(code, kExitOk);
    EXPECT_EQ(read("env.txt"), "x");
}

TEST_F(RunnerTest, OneArgumentReachesTheStepAndItsEcho) {
    addTarget("t", {"echo > out.txt"});

    const int code = runNamed({"t"}, {"--a=1"});

    EXPECT_EQ(code, kExitOk);
    EXPECT_EQ(read("out.txt"), "--a=1\n");
    EXPECT_EQ(log_.str(), "> t: echo > out.txt --a=1\n");
}

TEST_F(RunnerTest, SeveralArgumentsReachTheStepInOrder) {
    addTarget("t", {"echo > out.txt"});

    const int code = runNamed({"t"}, {"x", "--a=1", "b"});

    EXPECT_EQ(code, kExitOk);
    EXPECT_EQ(read("out.txt"), "x --a=1 b\n");
    EXPECT_EQ(log_.str(), "> t: echo > out.txt x --a=1 b\n");
}

TEST_F(RunnerTest, OnlyTheNamedTargetsLastStepGetsTheArguments) {
    addTarget("a", {"echo a > a.txt"});
    addTarget("t", {"echo first > first.txt", "echo last > last.txt"}, {"a"});

    const int code = runNamed({"t"}, {"x", "--a=1"});

    EXPECT_EQ(code, kExitOk);
    EXPECT_EQ(read("a.txt"), "a\n");
    EXPECT_EQ(read("first.txt"), "first\n");
    EXPECT_EQ(read("last.txt"), "last x --a=1\n");
    EXPECT_EQ(log_.str(),
              "> a: echo a > a.txt\n"
              "> t: echo first > first.txt\n"
              "> t: echo last > last.txt x --a=1\n");
}

TEST_F(RunnerTest, ALastStepThatFailsWithArgumentsLogsItsNumberAndCode) {
    addTarget("t", {"true", "sh -c 'exit 3'"});

    const int code = runNamed({"t"}, {"x"});

    EXPECT_EQ(code, kExitTargetFailed);
    EXPECT_EQ(log_.str(), "> t: true\n> t: sh -c 'exit 3' x\nnotch: target 't' failed: step 2 exited with 3\n");
}

}  // namespace
}  // namespace notch
