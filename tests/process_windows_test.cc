#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
// After windows.h, which it needs.
#include <shellapi.h>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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

// The programs runCaptured starts in these tests are this test executable
// itself. With kChildVariable set it acts as the named program and exits
// before GoogleTest starts. That gives exact bytes and arguments, which
// cmd.exe, with its own quoting rules, can't.
constexpr const wchar_t *kChildVariable = L"NOTCH_TEST_CHILD";

// More than any pipe holds.
constexpr std::size_t kFloodSize = 2 * 1024 * 1024;

void writeAll(DWORD stream, std::string_view text) {
    const HANDLE handle = GetStdHandle(stream);
    while (!text.empty()) {
        DWORD written = 0;
        if (WriteFile(handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) == FALSE) {
            ExitProcess(90);
        }

        text.remove_prefix(written);
    }
}

std::string toUtf8(const std::wstring &text) {
    const std::u8string utf8 = std::filesystem::path(text).u8string();
    return std::string(utf8.begin(), utf8.end());
}

// Frees the array that CommandLineToArgvW allocates.
struct ArgumentsDeleter {
    void operator()(wchar_t **arguments) const { LocalFree(arguments); }
};

// Writes each argument to stdout, followed by a NUL byte.
void printArguments() {
    int count = 0;
    const std::unique_ptr<wchar_t *[], ArgumentsDeleter> arguments(CommandLineToArgvW(GetCommandLineW(), &count));
    if (arguments == nullptr) {
        ExitProcess(91);
    }

    for (int i = 1; i < count; ++i) {
        writeAll(STD_OUTPUT_HANDLE, toUtf8(arguments[static_cast<std::size_t>(i)]) + '\0');
    }
}

// Writes what it reads from stdin to stdout, then "end".
void printInput() {
    char buffer[256];
    DWORD count = 0;
    while (ReadFile(GetStdHandle(STD_INPUT_HANDLE), buffer, sizeof(buffer), &count, nullptr) != FALSE) {
        if (count == 0) {
            writeAll(STD_OUTPUT_HANDLE, "end");
            return;
        }
        writeAll(STD_OUTPUT_HANDLE, std::string_view(buffer, count));
    }
    ExitProcess(92);
}

// Fills stderr and stdout in turn, so reading them one after the other blocks.
void flood() {
    writeAll(STD_ERROR_HANDLE, std::string(kFloodSize, 'e'));
    writeAll(STD_OUTPUT_HANDLE, std::string(kFloodSize, 'o'));
    writeAll(STD_ERROR_HANDLE, std::string(kFloodSize, 'e'));
}

// Acts as the program named by kChildVariable and exits, or returns false
// when it isn't set.
bool runAsChild() {
    wchar_t value[32] = {};
    const DWORD length = GetEnvironmentVariableW(kChildVariable, value, 32);
    if (length == 0) return false;

    const std::wstring_view program(value, length < 32 ? length : 0);
    if (program == L"arguments") {
        printArguments();
    } else if (program == L"input") {
        printInput();
    } else if (program == L"flood") {
        flood();
    } else if (program == L"cwd") {
        writeAll(STD_OUTPUT_HANDLE, toUtf8(std::filesystem::current_path().native()));
    } else if (program == L"fail") {
        writeAll(STD_OUTPUT_HANDLE, "some output");
        writeAll(STD_ERROR_HANDLE, "a reason");
        ExitProcess(3);
    } else {
        ExitProcess(93);
    }

    ExitProcess(0);
}

// Initialized before main, so a child never reaches GoogleTest.
[[maybe_unused]] const bool kIsChild = runAsChild();

std::filesystem::path testExecutable() {
    std::wstring file(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, file.data(), static_cast<DWORD>(file.size()));
    file.resize(length);

    return std::filesystem::path(file);
}

// Runs this executable as the child program with args in cwd.
CapturedResult runChild(const wchar_t *program, const std::vector<std::string> &args, const std::filesystem::path &cwd) {
    const ScopedVariable child(kChildVariable, program);

    return runCaptured(testExecutable(), args, cwd);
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

TEST(ProcessWindowsTest, FindOnPathReturnsTheFirstMatchInPathOrder) {
    const TempDir dir;
    const std::filesystem::path first = dir.write("a/tool.exe", "");
    const std::filesystem::path second = dir.write("b/tool.exe", "");
    const std::wstring folders = second.parent_path().native() + L";" + first.parent_path().native();
    const ScopedVariable path(L"PATH", folders.c_str());

    EXPECT_EQ(findOnPath("tool"), second);
}

TEST(ProcessWindowsTest, FindOnPathTakesOnlyExeFiles) {
    const TempDir dir;
    dir.write("a/tool.cmd", "");
    dir.write("a/tool", "");
    dir.mkdir("b/tool.exe");
    const std::wstring folders = (dir.path() / "a").native() + L";" + (dir.path() / "b").native();
    const ScopedVariable path(L"PATH", folders.c_str());

    EXPECT_EQ(findOnPath("tool"), std::nullopt);
}

TEST(ProcessWindowsTest, FindOnPathSkipsEmptyEntries) {
    const TempDir dir;
    dir.write("tool.exe", "");
    const ScopedCurrentPath current(dir.path());
    const ScopedVariable path(L"PATH", L";;\"\";");

    EXPECT_EQ(findOnPath("tool"), std::nullopt);
}

TEST(ProcessWindowsTest, FindOnPathAcceptsAQuotedEntry) {
    const TempDir dir;
    const std::filesystem::path tool = dir.write("a b/tool.exe", "");
    const std::wstring folders = L"\"" + tool.parent_path().native() + L"\"";
    const ScopedVariable path(L"PATH", folders.c_str());

    EXPECT_EQ(findOnPath("tool"), tool);
}

TEST(ProcessWindowsTest, FindOnPathMakesARelativeEntryAbsolute) {
    const TempDir dir;
    const std::filesystem::path tool = dir.write("sub/tool.exe", "");
    const ScopedCurrentPath current(dir.path());
    const ScopedVariable path(L"PATH", L"sub");

    EXPECT_EQ(findOnPath("tool"), tool);
}

TEST(ProcessWindowsTest, FindOnPathWithoutPathFindsNothing) {
    const ScopedVariable path(L"PATH", nullptr);

    EXPECT_EQ(findOnPath("cmd"), std::nullopt);
}

TEST(ProcessWindowsTest, CapturedProgramGetsItsArgumentsUnchanged) {
    const TempDir dir;
    const std::vector<std::string> args = {"plain", "two words", "", R"(say "hi")", R"(a\"b)", R"(C:\a b\)", "one\ntwo\r\n",
                                           "%PATH% & ^ | > *", "\xC3\xA9\xF0\x9F\x98\x80"};
    std::string expected;
    for (const std::string &arg : args) {
        expected += arg + '\0';
    }

    const CapturedResult result = runChild(L"arguments", args, dir.path());

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(result.out, expected);
    EXPECT_EQ(result.err, "");
}

TEST(ProcessWindowsTest, CapturedProgramReportsItsExitCodeAndBothStreams) {
    const TempDir dir;

    const CapturedResult result = runChild(L"fail", {}, dir.path());

    EXPECT_EQ(result.exit_code, 3);
    EXPECT_EQ(result.out, "some output");
    EXPECT_EQ(result.err, "a reason");
}

TEST(ProcessWindowsTest, CapturedProgramCanFillBothStreams) {
    const TempDir dir;

    const CapturedResult result = runChild(L"flood", {}, dir.path());

    // Not EXPECT_EQ, which would print megabytes on failure.
    EXPECT_EQ(result.exit_code, 0);
    EXPECT_TRUE(result.out == std::string(kFloodSize, 'o')) << result.out.size() << " bytes";
    EXPECT_TRUE(result.err == std::string(2 * kFloodSize, 'e')) << result.err.size() << " bytes";
}

TEST(ProcessWindowsTest, CapturedProgramReadsAnEmptyStdin) {
    const TempDir dir;

    const CapturedResult result = runChild(L"input", {}, dir.path());

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(result.out, "end");
}

TEST(ProcessWindowsTest, CapturedProgramRunsInCwd) {
    const TempDir dir;
    const std::filesystem::path sub = dir.mkdir("sub folder");

    const CapturedResult result = runChild(L"cwd", {}, sub);

    EXPECT_EQ(result.out, toUtf8(sub.native()));
}

TEST(ProcessWindowsTest, CapturedProgramWithAMissingCwdThrowsNamingTheFolder) {
    const TempDir dir;
    const std::filesystem::path missing = dir.path() / "missing";

    try {
        runChild(L"cwd", {}, missing);
        FAIL() << "expected StepStartError";
    } catch (const StepStartError &error) {
        EXPECT_NE(std::string(error.what()).find(toUtf8(missing.native())), std::string::npos) << error.what();
    }
}

TEST(ProcessWindowsTest, CapturedProgramWithAFileAsCwdThrows) {
    const TempDir dir;

    EXPECT_THROW(runChild(L"cwd", {}, dir.write("file.txt", "")), StepStartError);
}

TEST(ProcessWindowsTest, CapturedProgramThatIsMissingThrows) {
    const TempDir dir;

    EXPECT_THROW(runCaptured(dir.path() / "missing.exe", {}, dir.path()), StepStartError);
}

TEST(ProcessWindowsTest, GitFoundOnPathRunsCaptured) {
    const std::optional<std::filesystem::path> git = findOnPath("git");
    if (!git) GTEST_SKIP() << "no git.exe on PATH";

    const TempDir dir;
    const std::vector<std::string> args = {"--version"};

    const CapturedResult result = runCaptured(*git, args, dir.path());

    EXPECT_TRUE(git->is_absolute());
    EXPECT_EQ(result.exit_code, 0);
    EXPECT_TRUE(result.out.starts_with("git version ")) << result.out;
}

}  // namespace
}  // namespace notch
