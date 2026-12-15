#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>

#include <gtest/gtest.h>

#include "notch/process.h"
#include "test_support.h"

namespace notch {
namespace {

// Sets a variable in the test process's environment for as long as it lives,
// then restores its old value, or removes it when it had none.
class ScopedVariable {
public:
    ScopedVariable(const wchar_t *name, const wchar_t *value)
        : name_(name) {
        const DWORD size = GetEnvironmentVariableW(name, nullptr, 0);
        if (size > 0) {
            std::wstring old(size, L'\0');
            const DWORD written = GetEnvironmentVariableW(name, old.data(), size);
            old.resize(written < size ? written : 0);
            previous_ = old;
        }

        SetEnvironmentVariableW(name, value);
    }

    ScopedVariable(const ScopedVariable &) = delete;
    ScopedVariable &operator=(const ScopedVariable &) = delete;

    ~ScopedVariable() {
        SetEnvironmentVariableW(name_.c_str(), previous_ ? previous_->c_str() : nullptr);
    }

private:
    std::wstring name_;
    std::optional<std::wstring> previous_;
};

std::filesystem::path systemFolder() {
    wchar_t folder[MAX_PATH + 1] = {};
    const UINT length = GetSystemDirectoryW(folder, MAX_PATH + 1);

    return std::filesystem::path(std::wstring(folder, length));
}

// The cmd.exe Shell, found with PATH holding only the system folder.
Shell cmdShell() {
    const ScopedVariable path(L"PATH", systemFolder().c_str());

    return findShell();
}

// file's content without its trailing line break and spaces.
std::string readTrimmed(const std::filesystem::path &file) {
    std::ifstream stream(file, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};

    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) {
        text.pop_back();
    }

    return text;
}

TEST(ProcessWindowsTest, FindShellFallsBackToCmdWithoutShOnPath) {
    const ScopedVariable path(L"PATH", systemFolder().c_str());

    const Shell shell = findShell();

    EXPECT_EQ(shell.kind, ShellKind::kCmd);
    EXPECT_EQ(shell.program, systemFolder() / L"cmd.exe");
}

TEST(ProcessWindowsTest, CmdStepWritesItsOutput) {
    const TempDir dir;

    const StepResult result = runStep(cmdShell(), "echo ok>out.txt", dir.path(), {});

    EXPECT_EQ(result.end, StepResult::End::kExited);
    EXPECT_EQ(result.code, 0);
    EXPECT_EQ(readTrimmed(dir.path() / "out.txt"), "ok");
}

TEST(ProcessWindowsTest, CmdStepExitCodeIsReported) {
    const TempDir dir;

    const StepResult result = runStep(cmdShell(), "exit /b 3", dir.path(), {});

    EXPECT_EQ(result.end, StepResult::End::kExited);
    EXPECT_EQ(result.code, 3);
}

TEST(ProcessWindowsTest, ControlCExitIsAnInterrupt) {
    const TempDir dir;

    // -1073741510 is STATUS_CONTROL_C_EXIT (0xC000013A) as a signed number.
    const StepResult result = runStep(cmdShell(), "exit /b -1073741510", dir.path(), {});

    EXPECT_EQ(result.end, StepResult::End::kInterrupted);
    EXPECT_EQ(result.code, 0);
}

TEST(ProcessWindowsTest, CmdStepRunsInCwd) {
    const TempDir dir;
    const std::filesystem::path sub = dir.mkdir("sub");

    runStep(cmdShell(), "cd>out.txt", sub, {});

    EXPECT_EQ(readTrimmed(sub / "out.txt"), sub.string());
}

TEST(ProcessWindowsTest, EnvOverrideReplacesTheInheritedVariableIgnoringCase) {
    const TempDir dir;
    const ScopedVariable inherited(L"NOTCH_T", L"y");

    runStep(cmdShell(), "echo %NOTCH_T%>out.txt", dir.path(), {{"notch_t", "x"}});

    EXPECT_EQ(readTrimmed(dir.path() / "out.txt"), "x");
}

TEST(ProcessWindowsTest, InheritedVariableReachesTheStep) {
    const TempDir dir;
    const ScopedVariable inherited(L"NOTCH_INHERITED", L"z");

    runStep(cmdShell(), "echo %NOTCH_INHERITED%>out.txt", dir.path(), {{"NOTCH_OTHER", "x"}});

    EXPECT_EQ(readTrimmed(dir.path() / "out.txt"), "z");
}

TEST(ProcessWindowsTest, MissingCwdThrowsStepStartError) {
    const TempDir dir;

    EXPECT_THROW(runStep(cmdShell(), "echo never", dir.path() / "missing", {}), StepStartError);
}

TEST(ProcessWindowsTest, ShOnPathRunsShSyntax) {
    const Shell shell = findShell();
    if (shell.kind != ShellKind::kSh) GTEST_SKIP() << "no sh.exe on PATH";

    const TempDir dir;

    const StepResult result = runStep(shell, R"(test -n "a" && echo ok > out.txt)", dir.path(), {});

    EXPECT_EQ(shell.program.filename(), std::filesystem::path(L"sh.exe"));
    EXPECT_TRUE(shell.program.is_absolute());
    EXPECT_EQ(result.end, StepResult::End::kExited);
    EXPECT_EQ(result.code, 0);
    EXPECT_EQ(readTrimmed(dir.path() / "out.txt"), "ok");
}

}  // namespace
}  // namespace notch
