#include "notch/process.h"

#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <vector>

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

// Writes a file at relative in dir that anyone may execute.
std::filesystem::path writeProgram(const TempDir &dir, const std::filesystem::path &relative) {
    const std::filesystem::path file = dir.write(relative, "#!/bin/sh\nexit 0\n");
    std::filesystem::permissions(file, std::filesystem::perms::owner_all);

    return file;
}

// Runs script with /bin/sh through runCaptured; args are its $1, $2 and on.
CapturedResult captureScript(const std::string &script, const std::filesystem::path &cwd,
                             const std::vector<std::string> &args = {}) {
    std::vector<std::string> all = {"-c", script, "sh"};
    all.insert(all.end(), args.begin(), args.end());

    return runCaptured("/bin/sh", all, cwd);
}

// The lowest descriptor that is free in the test process.
int lowestFreeDescriptor() {
    const int fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
    close(fd);

    return fd;
}

// The descriptors 3 to 9 that a program started by the test process inherits,
// one per line.
std::string inheritableDescriptors() {
    std::string list;
    for (int fd = 3; fd <= 9; ++fd) {
        const int flags = fcntl(fd, F_GETFD);
        if (flags >= 0 && (flags & FD_CLOEXEC) == 0) {
            list += std::to_string(fd) + "\n";
        }
    }

    return list;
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

TEST(ProcessTest, FindOnPathReturnsTheFirstMatchInPathOrder) {
    const TempDir dir;
    dir.mkdir("none");
    const std::filesystem::path first = writeProgram(dir, "first/tool");
    writeProgram(dir, "second/tool");
    const std::string root = dir.path().string();
    const ScopedEnvironmentVariable path("PATH", root + "/none:" + root + "/first:" + root + "/second");

    EXPECT_EQ(findOnPath("tool"), first);
}

TEST(ProcessTest, FindOnPathSkipsFoldersAndFilesNotchMayNotExecute) {
    const TempDir dir;
    dir.mkdir("folder/tool");
    const std::filesystem::path plain = dir.write("plain/tool", "text");
    std::filesystem::permissions(plain, std::filesystem::perms::owner_read);
    const std::filesystem::path program = writeProgram(dir, "bin/tool");
    const std::string root = dir.path().string();
    const ScopedEnvironmentVariable path("PATH", root + "/folder:" + root + "/plain:" + root + "/bin");

    EXPECT_EQ(findOnPath("tool"), program);
}

TEST(ProcessTest, FindOnPathFindsASymlinkToAProgram) {
    const TempDir dir;
    const std::filesystem::path program = writeProgram(dir, "real/tool-1.0");
    const std::filesystem::path link = dir.mkdir("bin") / "tool";
    std::filesystem::create_symlink(program, link);
    const ScopedEnvironmentVariable path("PATH", link.parent_path().string());

    EXPECT_EQ(findOnPath("tool"), link);
}

TEST(ProcessTest, FindOnPathMakesARelativeEntryAbsolute) {
    const TempDir dir;
    const std::filesystem::path program = writeProgram(dir, "bin/tool");
    const ScopedCurrentPath current(dir.path());
    const ScopedEnvironmentVariable path("PATH", "bin");

    EXPECT_EQ(findOnPath("tool"), program);
}

TEST(ProcessTest, FindOnPathSkipsEmptyEntries) {
    const TempDir dir;
    writeProgram(dir, "tool");
    const ScopedCurrentPath current(dir.path());
    const std::string none = dir.mkdir("none").string();

    for (const std::string &value : {std::string(), ":" + none, none + "::" + none, none + ":"}) {
        const ScopedEnvironmentVariable path("PATH", value);

        EXPECT_EQ(findOnPath("tool"), std::nullopt) << "PATH=" << value;
    }
}

TEST(ProcessTest, FindOnPathReturnsNoneWhenNoFolderHoldsTheProgram) {
    const TempDir dir;
    const ScopedEnvironmentVariable path("PATH", dir.path().string());

    EXPECT_EQ(findOnPath("tool"), std::nullopt);
}

TEST(ProcessTest, FindOnPathReturnsNoneWhenPathIsNotSet) {
    const ScopedEnvironmentVariable path("PATH", std::nullopt);

    EXPECT_EQ(findOnPath("sh"), std::nullopt);
}

TEST(ProcessTest, RunCapturedSeparatesStdoutAndStderr) {
    const TempDir dir;

    const CapturedResult result = captureScript("echo to out; echo to err >&2", dir.path());

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(result.out, "to out\n");
    EXPECT_EQ(result.err, "to err\n");
}

TEST(ProcessTest, RunCapturedPassesArgumentsUnchangedAndKeepsNulBytes) {
    const TempDir dir;
    const std::vector<std::string> args = {"two words", "", R"(it's "quoted" \ $HOME *)", "line\nbreak\n", "\u00e9"};

    const CapturedResult result = captureScript(R"(printf '%s\0' "$@")", dir.path(), args);

    std::string expected;
    for (const std::string &arg : args) {
        expected += arg + '\0';
    }
    EXPECT_EQ(result.out, expected);
}

TEST(ProcessTest, RunCapturedReturnsANonZeroExitCodeWithTheOutput) {
    const TempDir dir;

    const CapturedResult result = captureScript("echo why >&2; exit 3", dir.path());

    EXPECT_EQ(result.exit_code, 3);
    EXPECT_EQ(result.err, "why\n");
}

TEST(ProcessTest, RunCapturedReportsASignalAs128PlusItsNumber) {
    const TempDir dir;

    EXPECT_EQ(captureScript("kill -TERM $$", dir.path()).exit_code, 128 + SIGTERM);
    EXPECT_EQ(captureScript("kill -KILL $$", dir.path()).exit_code, 128 + SIGKILL);
}

TEST(ProcessTest, RunCapturedGivesTheProgramAnEmptyStdin) {
    const TempDir dir;

    const CapturedResult result = captureScript("cat && echo end", dir.path());

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(result.out, "end\n");
}

TEST(ProcessTest, RunCapturedReadsMoreThanAPipeHoldsOnBothStreams) {
    const TempDir dir;
    constexpr std::size_t kSize = 1536 * 1024;

    // Each stream is filled while the other one is idle, in both orders.
    const CapturedResult result = captureScript(
            "head -c 786432 /dev/zero >&2; head -c 1572864 /dev/zero; head -c 786432 /dev/zero >&2", dir.path());

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_TRUE(result.out == std::string(kSize, '\0')) << result.out.size() << " bytes on stdout";
    EXPECT_TRUE(result.err == std::string(kSize, '\0')) << result.err.size() << " bytes on stderr";
}

TEST(ProcessTest, RunCapturedKeepsReadingAfterTheProgramClosesOneStream) {
    const TempDir dir;

    const CapturedResult result = captureScript("exec 2>&-; head -c 1572864 /dev/zero", dir.path());

    EXPECT_EQ(result.out.size(), 1572864u);
    EXPECT_EQ(result.err, "");
}

TEST(ProcessTest, RunCapturedRunsInCwd) {
    const TempDir dir;
    const std::filesystem::path sub = dir.mkdir("sub");

    EXPECT_EQ(captureScript("pwd -P", sub).out, sub.string() + "\n");
}

TEST(ProcessTest, RunCapturedPassesTheEnvironmentThrough) {
    const TempDir dir;
    const ScopedEnvironmentVariable inherited("NOTCH_PROCESS_TEST_KEEP", "kept value");

    EXPECT_EQ(captureScript(R"(printf %s "$NOTCH_PROCESS_TEST_KEEP")", dir.path()).out, "kept value");
}

TEST(ProcessTest, RunCapturedLeaksNoDescriptorsToTheProgram) {
    const TempDir dir;
    const std::string expected = inheritableDescriptors();

    const CapturedResult result = captureScript(
            "for fd in 3 4 5 6 7 8 9; do if (: >&$fd) 2>/dev/null; then echo $fd; fi; done", dir.path());

    EXPECT_EQ(result.out, expected);
}

TEST(ProcessTest, RunCapturedClosesItsDescriptors) {
    const TempDir dir;
    const int before = lowestFreeDescriptor();

    captureScript("exit 0", dir.path());
    EXPECT_THROW(runCaptured(dir.path() / "missing", {}, dir.path()), StepStartError);

    EXPECT_EQ(lowestFreeDescriptor(), before);
}

TEST(ProcessTest, RunCapturedWorksWhenNotchHasNoStdio) {
    const TempDir dir;

    // In a child, so the test process keeps its own stdio.
    const pid_t pid = fork();
    ASSERT_GE(pid, 0);
    if (pid == 0) {
        close(0);
        close(1);
        close(2);

        int code = 1;
        try {
            const CapturedResult result = captureScript("cat; echo to out; echo to err >&2; exit 7", dir.path());
            code = result.exit_code == 7 && result.out == "to out\n" && result.err == "to err\n" ? 0 : 2;
        } catch (...) {
            code = 3;
        }
        _exit(code);
    }

    int status = 0;
    ASSERT_EQ(waitpid(pid, &status, 0), pid);
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 0);
}

TEST(ProcessTest, RunCapturedInAMissingCwdThrowsNamingTheFolder) {
    const TempDir dir;
    const std::filesystem::path missing = dir.path() / "missing";

    try {
        captureScript("exit 0", missing);
        FAIL() << "expected StepStartError";
    } catch (const StepStartError &error) {
        EXPECT_NE(std::string(error.what()).find(missing.string()), std::string::npos) << error.what();
    }
}

TEST(ProcessTest, RunCapturedWithAMissingProgramThrowsNamingIt) {
    const TempDir dir;
    const std::filesystem::path missing = dir.path() / "no-such-program";

    try {
        runCaptured(missing, {}, dir.path());
        FAIL() << "expected StepStartError";
    } catch (const StepStartError &error) {
        EXPECT_NE(std::string(error.what()).find(missing.string()), std::string::npos) << error.what();
    }
}

}  // namespace
}  // namespace notch
