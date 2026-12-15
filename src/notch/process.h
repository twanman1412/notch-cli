#ifndef NOTCH_PROCESS_H_
#define NOTCH_PROCESS_H_

#include <filesystem>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>

namespace notch {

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
// the Windows system folder.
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

// Thrown by runStep when the process can't be started. what() is the reason.
class StepStartError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Runs step through shell in cwd, with env merged over notch's own
// environment, stdio inherited, and waits for it. While it waits, notch
// ignores SIGINT and SIGQUIT (Unix) or Ctrl-C (Windows), and the Step
// receives them.
StepResult runStep(const Shell &shell, std::string_view step,
                   const std::filesystem::path &cwd,
                   const std::map<std::string, std::string> &env);

}  // namespace notch

#endif  // NOTCH_PROCESS_H_
