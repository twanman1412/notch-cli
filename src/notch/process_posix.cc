#include "notch/process.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstring>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "notch/process_support.h"

extern char **environ;

namespace notch {
namespace {

// What the child failed to do, sent to the parent with its errno.
enum class ChildStage : int {
    kChdir,
    kExec,
};

struct ChildError {
    ChildStage stage;
    int error;
};

// Ignores SIGINT and SIGQUIT in notch for as long as it lives, then restores
// the actions they had before.
class IgnoreInterrupts {
public:
    IgnoreInterrupts() {
        struct sigaction ignore{};
        ignore.sa_handler = SIG_IGN;
        sigemptyset(&ignore.sa_mask);
        sigaction(SIGINT, &ignore, &old_int_);
        sigaction(SIGQUIT, &ignore, &old_quit_);
    }

    IgnoreInterrupts(const IgnoreInterrupts &) = delete;
    IgnoreInterrupts &operator=(const IgnoreInterrupts &) = delete;

    ~IgnoreInterrupts() {
        sigaction(SIGINT, &old_int_, nullptr);
        sigaction(SIGQUIT, &old_quit_, nullptr);
    }

private:
    struct sigaction old_int_{};
    struct sigaction old_quit_{};
};

// Closes a file descriptor on destruction, unless it was closed already.
class FileDescriptor {
public:
    explicit FileDescriptor(int fd)
        : fd_(fd) {}

    FileDescriptor(const FileDescriptor &) = delete;
    FileDescriptor &operator=(const FileDescriptor &) = delete;

    ~FileDescriptor() { close(); }

    int get() const { return fd_; }

    void close() {
        if (fd_ < 0) return;

        ::close(fd_);
        fd_ = -1;
    }

private:
    int fd_;
};

std::string errorText(int error) {
    return std::strerror(error);
}

// The "NAME=value" entries of notch's own environment.
std::vector<std::string> ownEnvironment() {
    std::vector<std::string> entries;
    for (char **entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
        entries.emplace_back(*entry);
    }

    return entries;
}

// Pointers into strings, ended by a null pointer, as execve wants them.
std::vector<char *> pointersTo(std::vector<std::string> &strings) {
    std::vector<char *> pointers;
    pointers.reserve(strings.size() + 1);
    for (std::string &string : strings) {
        pointers.push_back(string.data());
    }
    pointers.push_back(nullptr);

    return pointers;
}

// A pipe whose ends are closed on exec. Throws StepStartError when it can't
// be made.
void makeCloseOnExecPipe(int (&fds)[2]) {
    if (pipe(fds) != 0) throw StepStartError("cannot create a pipe: " + errorText(errno));

    for (const int fd : fds) {
        if (fcntl(fd, F_SETFD, FD_CLOEXEC) != 0) {
            const int error = errno;
            ::close(fds[0]);
            ::close(fds[1]);
            throw StepStartError("cannot create a pipe: " + errorText(error));
        }
    }
}

// Runs in the forked child: only async-signal-safe calls from here on.
[[noreturn]] void execChild(const char *cwd, char *const argv[], char *const envp[], int report_fd) {
    struct sigaction default_action{};
    default_action.sa_handler = SIG_DFL;
    sigemptyset(&default_action.sa_mask);
    sigaction(SIGINT, &default_action, nullptr);
    sigaction(SIGQUIT, &default_action, nullptr);

    ChildError failure{ChildStage::kChdir, 0};
    if (chdir(cwd) == 0) {
        execve(argv[0], argv, envp);
        failure.stage = ChildStage::kExec;
    }
    failure.error = errno;

    ssize_t written;
    do {
        written = write(report_fd, &failure, sizeof failure);
    } while (written < 0 && errno == EINTR);
    _exit(127);
}

// Reads what the child reported before exec. Returns true and fills failure
// when the child failed to start the Step.
bool readChildError(int fd, ChildError &failure) {
    ssize_t count;
    do {
        count = read(fd, &failure, sizeof failure);
    } while (count < 0 && errno == EINTR);

    return count == static_cast<ssize_t>(sizeof failure);
}

// Waits for pid to end and returns its status.
int waitFor(pid_t pid) {
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) throw StepStartError("cannot wait for the step: " + errorText(errno));
    }

    return status;
}

StepResult resultOf(int status) {
    if (WIFEXITED(status)) return {StepResult::End::kExited, WEXITSTATUS(status)};
    if (WTERMSIG(status) == SIGINT) return {StepResult::End::kInterrupted, 0};

    return {StepResult::End::kSignaled, WTERMSIG(status)};
}

}  // namespace

Shell findShell() {
    return {ShellKind::kSh, "/bin/sh"};
}

StepResult runStep(const Shell &shell, std::string_view step, const std::filesystem::path &cwd,
                   const std::map<std::string, std::string> &env) {
    // Everything the child needs is built here, so it doesn't allocate.
    std::vector<std::string> arguments = {shell.program.string(), "-c", std::string(step)};
    std::vector<char *> argv = pointersTo(arguments);
    std::vector<std::string> environment = mergeEnvironment(ownEnvironment(), env, false);
    std::vector<char *> envp = pointersTo(environment);
    const std::string folder = cwd.string();

    int fds[2];
    makeCloseOnExecPipe(fds);
    FileDescriptor read_end(fds[0]);
    FileDescriptor write_end(fds[1]);

    const IgnoreInterrupts ignore_interrupts;

    const pid_t pid = fork();
    if (pid < 0) throw StepStartError("cannot start a process: " + errorText(errno));
    if (pid == 0) {
        execChild(folder.c_str(), argv.data(), envp.data(), write_end.get());
    }

    write_end.close();

    ChildError failure{};
    const bool failed = readChildError(read_end.get(), failure);
    const int status = waitFor(pid);

    if (failed && failure.stage == ChildStage::kChdir) throw StepStartError(folder + ": " + errorText(failure.error));
    if (failed) throw StepStartError(arguments[0] + ": " + errorText(failure.error));

    return resultOf(status);
}

std::optional<std::filesystem::path> findOnPath(std::string_view /*name*/) {
    throw std::logic_error("not implemented");
}

CapturedResult runCaptured(const std::filesystem::path & /*program*/, std::span<const std::string> /*args*/,
                           const std::filesystem::path & /*cwd*/) {
    throw std::logic_error("not implemented");
}

}  // namespace notch
