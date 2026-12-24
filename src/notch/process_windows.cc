#include "notch/process.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cwchar>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "notch/process_support.h"

namespace notch {
namespace {

// The exit code of a console process ended by Ctrl-C or Ctrl-Break.
constexpr DWORD kControlCExit = 0xC000013A;

// Closes a kernel handle when it goes out of scope.
class Handle {
public:
    explicit Handle(HANDLE handle)
        : handle_(handle) {}

    Handle(const Handle &) = delete;
    Handle &operator=(const Handle &) = delete;

    ~Handle() {
        if (handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
        }
    }

    HANDLE get() const { return handle_; }

private:
    HANDLE handle_;
};

// Keeps notch alive through Ctrl-C and Ctrl-Break: the Step, which shares
// the console, receives them and decides.
BOOL WINAPI ignoreInterrupt(DWORD type) {
    return type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT ? TRUE : FALSE;
}

// Installs ignoreInterrupt for as long as it lives.
class InterruptGuard {
public:
    InterruptGuard()
        : installed_(SetConsoleCtrlHandler(ignoreInterrupt, TRUE) != FALSE) {}

    InterruptGuard(const InterruptGuard &) = delete;
    InterruptGuard &operator=(const InterruptGuard &) = delete;

    ~InterruptGuard() {
        if (installed_) {
            SetConsoleCtrlHandler(ignoreInterrupt, FALSE);
        }
    }

private:
    bool installed_;
};

struct LocalDeleter {
    void operator()(wchar_t *memory) const { LocalFree(memory); }
};

struct EnvironmentStringsDeleter {
    void operator()(wchar_t *block) const { FreeEnvironmentStringsW(block); }
};

// text, converted from UTF-8 to UTF-16. Throws StepStartError when text is
// not valid UTF-8.
std::wstring widen(std::string_view text) {
    if (text.empty()) return {};
    if (text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) throw StepStartError("text too long for Windows");

    const int size = static_cast<int>(text.size());
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, nullptr, 0);
    if (length <= 0) throw StepStartError("invalid UTF-8 in a step, cwd or env");

    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, wide.data(), length);
    return wide;
}

// text, converted from UTF-16 to UTF-8. Unpaired surrogates become U+FFFD.
std::string narrow(std::wstring_view text) {
    if (text.empty()) return {};
    if (text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) return {};

    const int size = static_cast<int>(text.size());
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), size, nullptr, 0, nullptr, nullptr);
    if (length <= 0) return {};

    std::string utf8(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), size, utf8.data(), length, nullptr, nullptr);
    return utf8;
}

// The system's message for error, in UTF-8, without its trailing line break.
std::string errorText(DWORD error) {
    wchar_t *buffer = nullptr;
    const DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                        nullptr, error, 0, reinterpret_cast<wchar_t *>(&buffer), 0, nullptr);
    const std::unique_ptr<wchar_t, LocalDeleter> owner(buffer);
    if (length == 0 || buffer == nullptr) return "Windows error " + std::to_string(error);

    std::wstring_view text(buffer, length);
    while (!text.empty() && (text.back() == L'\n' || text.back() == L'\r' || text.back() == L' ')) {
        text.remove_suffix(1);
    }

    return narrow(text);
}

// The value of the environment variable name, or empty when it is not set.
std::wstring environmentVariable(const wchar_t *name) {
    std::wstring value;
    DWORD size = GetEnvironmentVariableW(name, nullptr, 0);

    while (size > 0) {
        value.resize(size);
        const DWORD written = GetEnvironmentVariableW(name, value.data(), size);
        if (written < size) {
            value.resize(written);
            return value;
        }
        size = written;
    }

    return {};
}

// notch's own environment, as "NAME=value" entries in UTF-8.
std::vector<std::string> currentEnvironment() {
    const std::unique_ptr<wchar_t, EnvironmentStringsDeleter> block(GetEnvironmentStringsW());
    if (block == nullptr) throw StepStartError("cannot read the environment: " + errorText(GetLastError()));

    std::vector<std::string> entries;
    for (const wchar_t *entry = block.get(); *entry != L'\0'; entry += std::wcslen(entry) + 1) {
        entries.push_back(narrow(entry));
    }

    return entries;
}

// The name of a "NAME=value" entry. A leading '=' belongs to the name, as in
// "=C:=C:\".
std::wstring_view variableName(std::wstring_view entry) {
    return entry.substr(0, entry.find(L'=', 1));
}

// Windows wants an environment block sorted by name, ignoring case.
bool nameLess(const std::wstring &a, const std::wstring &b) {
    const std::wstring_view name_a = variableName(a);
    const std::wstring_view name_b = variableName(b);

    return CompareStringOrdinal(name_a.data(), static_cast<int>(name_a.size()), name_b.data(), static_cast<int>(name_b.size()), TRUE) == CSTR_LESS_THAN;
}

// The UTF-16 environment block for a Step: notch's environment with env
// merged over it, sorted, each entry ended by a null and the block by
// another.
std::wstring environmentBlock(const std::map<std::string, std::string> &env) {
    std::vector<std::wstring> entries;
    for (const std::string &entry : mergeEnvironment(currentEnvironment(), env, true)) {
        entries.push_back(widen(entry));
    }

    std::stable_sort(entries.begin(), entries.end(), nameLess);

    std::wstring block;
    for (const std::wstring &entry : entries) {
        block += entry;
        block += L'\0';
    }
    if (entries.empty()) {
        block += L'\0';
    }
    block += L'\0';

    return block;
}

// The reason CreateProcessW failed with error, naming cwd when it is not a
// folder.
std::string startFailure(DWORD error, const std::filesystem::path &cwd) {
    const std::string reason = errorText(error);

    std::error_code status;
    if (!cwd.empty() && !std::filesystem::is_directory(cwd, status)) return narrow(cwd.native()) + ": " + reason;

    return reason;
}

}  // namespace

Shell findShell() {
    const std::wstring path = environmentVariable(L"PATH");

    std::size_t start = 0;
    while (start <= path.size()) {
        std::size_t end = path.find(L';', start);
        if (end == std::wstring::npos) {
            end = path.size();
        }

        std::wstring_view entry = std::wstring_view(path).substr(start, end - start);
        if (entry.size() >= 2 && entry.front() == L'"' && entry.back() == L'"') {
            entry = entry.substr(1, entry.size() - 2);
        }
        start = end + 1;

        if (entry.empty()) continue;

        const std::filesystem::path candidate = std::filesystem::path(entry) / L"sh.exe";
        std::error_code status;
        if (!std::filesystem::is_regular_file(candidate, status)) continue;

        const std::filesystem::path program = std::filesystem::absolute(candidate, status);
        return Shell{ShellKind::kSh, status ? candidate : program};
    }

    const UINT size = GetSystemDirectoryW(nullptr, 0);
    std::wstring folder(size, L'\0');
    const UINT written = size == 0 ? 0 : GetSystemDirectoryW(folder.data(), size);
    if (written == 0 || written >= size) throw StepStartError("cannot find the Windows system folder: " + errorText(GetLastError()));

    folder.resize(written);
    return Shell{ShellKind::kCmd, std::filesystem::path(folder) / L"cmd.exe"};
}

StepResult runStep(const Shell &shell, std::string_view step, const std::filesystem::path &cwd,
                   const std::map<std::string, std::string> &env) {
    std::wstring command_line = widen(windowsCommandLine(shell, step));
    std::wstring environment = environmentBlock(env);
    const std::filesystem::path directory = std::filesystem::path(cwd).make_preferred();

    STARTUPINFOW startup{};
    startup.cb = static_cast<DWORD>(sizeof(startup));
    PROCESS_INFORMATION process{};

    const InterruptGuard interrupt_guard;

    const BOOL started = CreateProcessW(shell.program.c_str(), command_line.data(), nullptr, nullptr, TRUE,
                                        CREATE_UNICODE_ENVIRONMENT, environment.data(),
                                        directory.empty() ? nullptr : directory.c_str(), &startup, &process);
    if (started == FALSE) throw StepStartError(startFailure(GetLastError(), directory));

    const Handle process_handle(process.hProcess);
    const Handle thread_handle(process.hThread);

    if (WaitForSingleObject(process_handle.get(), INFINITE) != WAIT_OBJECT_0) {
        throw StepStartError("cannot wait for a step: " + errorText(GetLastError()));
    }

    DWORD exit_code = 0;
    if (GetExitCodeProcess(process_handle.get(), &exit_code) == FALSE) {
        throw StepStartError("cannot read a step's exit code: " + errorText(GetLastError()));
    }

    if (exit_code == kControlCExit) return StepResult{StepResult::End::kInterrupted, 0};

    return StepResult{StepResult::End::kExited, static_cast<int>(exit_code)};
}

std::optional<std::filesystem::path> findOnPath(std::string_view /*name*/) {
    throw std::logic_error("not implemented");
}

CapturedResult runCaptured(const std::filesystem::path & /*program*/, std::span<const std::string> /*args*/,
                           const std::filesystem::path & /*cwd*/) {
    throw std::logic_error("not implemented");
}

}  // namespace notch
