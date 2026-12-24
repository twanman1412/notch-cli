#ifndef NOTCH_PROCESS_H_
#define NOTCH_PROCESS_H_

#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace notch {

// Which command-line syntax a Shell takes: sh -c, or cmd.exe /d /s /c.
enum class ShellKind {
    kSh,
    kCmd,
};

// The program that runs each Step.
struct Shell {
    ShellKind kind;
    std::filesystem::path program;  // absolute: /bin/sh, sh.exe found on PATH, or cmd.exe
};

// Unix: /bin/sh. Windows: the first sh.exe on PATH, otherwise cmd.exe from
// the Windows system folder. Throws StepStartError on Windows when the system
// folder can't be read; never throws on Unix.
Shell findShell();

// How a Step's process ended.
struct StepResult {
    enum class End {
        kExited,
        kSignaled,
        kInterrupted,
    };
    End end;
    int code;  // exit code for kExited, signal number for kSignaled; 0 for kInterrupted
};

// Thrown by runStep and runCaptured when the process can't be started or
// waited for, or its output can't be read, and by findShell when no Shell
// can be found. what() is the reason.
class StepStartError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Runs step through shell in cwd, with env merged over notch's own
// environment, stdio inherited, and waits for it. While it waits, notch
// ignores SIGINT and SIGQUIT (Unix) or Ctrl-C (Windows), and the Step
// receives them. Throws StepStartError when the process can't be started,
// waited for or its exit code read.
StepResult runStep(const Shell &shell, std::string_view step,
                   const std::filesystem::path &cwd,
                   const std::map<std::string, std::string> &env);

// How a program run by runCaptured ended, and everything it wrote.
struct CapturedResult {
    int exit_code;    // the program's own, or 128 + signal when a signal ended it (Unix)
    std::string out;  // stdout, byte for byte; may hold NUL bytes
    std::string err;  // stderr, byte for byte; may hold NUL bytes
};

// The absolute path of the first program called name in the folders on PATH,
// in PATH order, or std::nullopt when there is none or PATH is not set. name
// has no folder and no extension. Unix: a regular file notch may execute.
// Windows: a regular file called <name>.exe; no other extension is tried.
// Empty PATH entries are skipped. Never runs the program.
std::optional<std::filesystem::path> findOnPath(std::string_view name);

// Runs program directly, without the Shell, in cwd, and waits for it.
//
// program is an absolute path, such as findOnPath returns. args are its
// arguments without the program name; each reaches the program exactly as
// given, whatever spaces, quotes or newlines it holds, and may be empty. The
// program gets notch's own environment unchanged and reads an empty stdin.
// Its stdout and stderr are captured whole, however much it writes to either.
// notch's own signal handling is left alone, so Ctrl-C may end notch.
//
// A non-zero exit code is not an error: it is in the result. Throws
// StepStartError when the program can't be started (it is missing, or cwd is
// not a folder), its output can't be read, or it can't be waited for.
CapturedResult runCaptured(const std::filesystem::path &program, std::span<const std::string> args,
                           const std::filesystem::path &cwd);

}  // namespace notch

#endif  // NOTCH_PROCESS_H_
