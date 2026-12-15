#include "notch/process.h"

#include <signal.h>
#include <stdlib.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>

#include <gtest/gtest.h>

#include "test_support.h"

namespace notch {
namespace {

using Env = std::map<std::string, std::string>;
using End = StepResult::End;

// The whole content of file, or empty when it can't be read.
std::string readFile(const std::filesystem::path &file) {
    std::ifstream stream(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

// Sets an environment variable of the test process for as long as it lives,
// then restores its old value or unsets it.
class ScopedEnvVar {
public:
    ScopedEnvVar(const std::string &name, const std::string &value)
        : name_(name) {
        if (const char *old = getenv(name.c_str())) {
            previous_ = old;
        }

        setenv(name.c_str(), value.c_str(), 1);
    }

    ScopedEnvVar(const ScopedEnvVar &) = delete;
    ScopedEnvVar &operator=(const ScopedEnvVar &) = delete;

    ~ScopedEnvVar() {
        if (previous_) {
            setenv(name_.c_str(), previous_->c_str(), 1);
        } else {
            unsetenv(name_.c_str());
        }
    }

private:
    std::string name_;
    std::optional<std::string> previous_;
};

// The handler SIGINT has in the test process right now.
void (*currentSigintHandler())(int) {
    struct sigaction action{};
    sigaction(SIGINT, nullptr, &action);
    return action.sa_handler;
}

TEST(ProcessTest, FindShellReturnsBinSh) {
    const Shell shell = findShell();

    EXPECT_EQ(shell.kind, ShellKind::kSh);
    EXPECT_EQ(shell.program, std::filesystem::path("/bin/sh"));
}

TEST(ProcessTest, ASucceedingStepExitsWithZeroAndRunsOnce) {
    const TempDir dir;

    const StepResult result = runStep(findShell(), "echo ok >> out.txt", dir.path(), {});

    EXPECT_EQ(result.end, End::kExited);
    EXPECT_EQ(result.code, 0);
    EXPECT_EQ(readFile(dir.path() / "out.txt"), "ok\n");
}

TEST(ProcessTest, AFailingStepReportsItsExitCode) {
    const TempDir dir;

    const StepResult result = runStep(findShell(), "exit 3", dir.path(), {});

    EXPECT_EQ(result.end, End::kExited);
    EXPECT_EQ(result.code, 3);
}

TEST(ProcessTest, TheStepGoesToTheShellUnchanged) {
    const TempDir dir;

    runStep(findShell(), R"(test -n "a" && echo 'it''s "ok"' > out.txt)", dir.path(), {});

    EXPECT_EQ(readFile(dir.path() / "out.txt"), "its \"ok\"\n");
}

TEST(ProcessTest, TheStepRunsInCwd) {
    const TempDir dir;
    const std::filesystem::path sub = dir.mkdir("sub");

    runStep(findShell(), "pwd -P > ../out.txt", sub, {});

    EXPECT_EQ(readFile(dir.path() / "out.txt"), sub.string() + "\n");
}

TEST(ProcessTest, EnvAddsAVariable) {
    const TempDir dir;

    runStep(findShell(), R"(printf %s "$NOTCH_PROCESS_TEST_NEW" > out.txt)", dir.path(),
            Env{{"NOTCH_PROCESS_TEST_NEW", "x"}});

    EXPECT_EQ(readFile(dir.path() / "out.txt"), "x");
}

TEST(ProcessTest, EnvReplacesAnInheritedVariable) {
    const TempDir dir;
    const ScopedEnvVar inherited("NOTCH_PROCESS_TEST_T", "y");

    runStep(findShell(), R"(printf %s "$NOTCH_PROCESS_TEST_T" > out.txt)", dir.path(),
            Env{{"NOTCH_PROCESS_TEST_T", "x"}});

    EXPECT_EQ(readFile(dir.path() / "out.txt"), "x");
}

TEST(ProcessTest, AnInheritedVariableNotInEnvPassesThrough) {
    const TempDir dir;
    const ScopedEnvVar inherited("NOTCH_PROCESS_TEST_KEEP", "kept value");

    runStep(findShell(), R"(printf %s "$NOTCH_PROCESS_TEST_KEEP" > out.txt)", dir.path(),
            Env{{"NOTCH_PROCESS_TEST_OTHER", "x"}});

    EXPECT_EQ(readFile(dir.path() / "out.txt"), "kept value");
}

TEST(ProcessTest, AStepKilledBySigtermIsSignaled) {
    const TempDir dir;

    const StepResult result = runStep(findShell(), "kill -TERM $$", dir.path(), {});

    EXPECT_EQ(result.end, End::kSignaled);
    EXPECT_EQ(result.code, SIGTERM);
}

TEST(ProcessTest, AStepKilledBySigintIsInterruptedAndNotchSurvives) {
    const TempDir dir;

    const StepResult result = runStep(findShell(), "kill -INT $$", dir.path(), {});

    EXPECT_EQ(result.end, End::kInterrupted);
    EXPECT_EQ(result.code, 0);
}

TEST(ProcessTest, AStepThatExits130ByItselfIsAnOrdinaryExit) {
    const TempDir dir;

    const StepResult result = runStep(findShell(), "exit 130", dir.path(), {});

    EXPECT_EQ(result.end, End::kExited);
    EXPECT_EQ(result.code, 130);
}

TEST(ProcessTest, NotchsSignalHandlersAreRestoredAfterTheStep) {
    const TempDir dir;
    const auto before = currentSigintHandler();

    runStep(findShell(), "exit 0", dir.path(), {});

    EXPECT_EQ(currentSigintHandler(), before);
}

TEST(ProcessTest, AMissingCwdThrowsNamingTheFolder) {
    const TempDir dir;
    const std::filesystem::path missing = dir.path() / "missing";

    try {
        runStep(findShell(), "echo never > ../out.txt", missing, {});
        FAIL() << "expected StepStartError";
    } catch (const StepStartError &error) {
        EXPECT_NE(std::string(error.what()).find(missing.string()), std::string::npos) << error.what();
    }
    EXPECT_FALSE(std::filesystem::exists(dir.path() / "out.txt"));
}

TEST(ProcessTest, AMissingShellThrows) {
    const TempDir dir;
    const Shell missing{ShellKind::kSh, dir.path() / "no-such-sh"};

    EXPECT_THROW(runStep(missing, "exit 0", dir.path(), {}), StepStartError);
}

}  // namespace
}  // namespace notch
