#include "notch/process.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "notch/process_support.h"

extern char **environ;

namespace notch {
namespace {

// What the child failed to do, sent to the parent with its errno.
enum class ChildStage : int {
    kRedirect,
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

    FileDescriptor(FileDescriptor &&other) noexcept
        : fd_(std::exchange(other.fd_, -1)) {}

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

// fd, or a copy of it above stdio's 0 to 2 when it is one of those, which
// happens when notch was started without stdio. The result is closed on exec.
// Throws StepStartError, starting with what failed, when that can't be done.
FileDescriptor aboveStdio(FileDescriptor fd, const std::string &what) {
    if (fd.get() > STDERR_FILENO) {
        if (fcntl(fd.get(), F_SETFD, FD_CLOEXEC) != 0) throw StepStartError(what + ": " + errorText(errno));

        return fd;
    }

    const int copy = fcntl(fd.get(), F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
    if (copy < 0) throw StepStartError(what + ": " + errorText(errno));

    return FileDescriptor(copy);
}

struct Pipe {
    FileDescriptor read_end;
    FileDescriptor write_end;
};

// A pipe whose ends are above stdio's descriptors and closed on exec. Throws
// StepStartError when it can't be made.
Pipe makePipe() {
    const std::string what = "cannot create a pipe";
    int fds[2];
    if (pipe(fds) != 0) throw StepStartError(what + ": " + errorText(errno));

    FileDescriptor read_end(fds[0]);
    FileDescriptor write_end(fds[1]);

    return {aboveStdio(std::move(read_end), what), aboveStdio(std::move(write_end), what)};
}

// An empty stdin for a program. Throws StepStartError when it can't be opened.
FileDescriptor openEmptyInput() {
    const std::string what = "cannot open /dev/null";
    const int fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
    if (fd < 0) throw StepStartError(what + ": " + errorText(errno));

    return aboveStdio(FileDescriptor(fd), what);
}

// The functions up to execChild run in the forked child: only
// async-signal-safe calls there.

// Undoes IgnoreInterrupts, so the Step receives both signals.
void restoreInterrupts() {
    struct sigaction default_action{};
    default_action.sa_handler = SIG_DFL;
    sigemptyset(&default_action.sa_mask);
    sigaction(SIGINT, &default_action, nullptr);
    sigaction(SIGQUIT, &default_action, nullptr);
}

// Tells the parent that stage failed with errno, and ends the child.
[[noreturn]] void reportAndExit(int report_fd, ChildStage stage) {
    const ChildError failure{stage, errno};

    ssize_t written;
    do {
        written = write(report_fd, &failure, sizeof failure);
    } while (written < 0 && errno == EINTR);
    _exit(127);
}

// Makes target, one of stdio's descriptors, a copy of fd that stays open on
// exec. fd is above stdio's descriptors.
void redirect(int fd, int target, int report_fd) {
    int result;
    do {
        result = dup2(fd, target);
    } while (result < 0 && errno == EINTR);

    if (result < 0) {
        reportAndExit(report_fd, ChildStage::kRedirect);
    }
}

[[noreturn]] void execChild(const char *cwd, char *const argv[], char *const envp[], int report_fd) {
    if (chdir(cwd) != 0) {
        reportAndExit(report_fd, ChildStage::kChdir);
    }

    execve(argv[0], argv, envp);
    reportAndExit(report_fd, ChildStage::kExec);
}

// Reads what the child reported before exec. Returns true and fills failure
// when the child failed to start the program.
bool readChildError(int fd, ChildError &failure) {
    ssize_t count;
    do {
        count = read(fd, &failure, sizeof failure);
    } while (count < 0 && errno == EINTR);

    return count == static_cast<ssize_t>(sizeof failure);
}

// The exception for what the child reported.
StepStartError startError(const ChildError &failure, const std::string &program, const std::string &cwd) {
    switch (failure.stage) {
        case ChildStage::kRedirect:
            return StepStartError("cannot redirect the output of " + program + ": " + errorText(failure.error));
        case ChildStage::kChdir:
            return StepStartError(cwd + ": " + errorText(failure.error));
        case ChildStage::kExec:
            break;
    }

    return StepStartError(program + ": " + errorText(failure.error));
}

// Waits for pid to end and returns its status. what names it in the error.
int waitFor(pid_t pid, const std::string &what) {
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) throw StepStartError("cannot wait for " + what + ": " + errorText(errno));
    }

    return status;
}

StepResult resultOf(int status) {
    if (WIFEXITED(status)) return {StepResult::End::kExited, WEXITSTATUS(status)};
    if (WTERMSIG(status) == SIGINT) return {StepResult::End::kInterrupted, 0};

    return {StepResult::End::kSignaled, WTERMSIG(status)};
}

// Reads both pipes until every writer has closed them, whichever has data
// first, so a program can't block on a full one. Throws StepStartError when
// reading fails.
void readBoth(const Pipe &out_pipe, const Pipe &err_pipe, CapturedResult &result) {
    const std::string what = "cannot read the program's output: ";
    std::array<pollfd, 2> polled = {{{out_pipe.read_end.get(), POLLIN, 0}, {err_pipe.read_end.get(), POLLIN, 0}}};
    const std::array<std::string *, 2> texts = {&result.out, &result.err};
    std::vector<char> buffer(64 * 1024);

    // poll skips an entry whose descriptor is negative.
    while (polled[0].fd >= 0 || polled[1].fd >= 0) {
        if (poll(polled.data(), polled.size(), -1) < 0) {
            if (errno == EINTR) continue;

            throw StepStartError(what + errorText(errno));
        }

        for (std::size_t i = 0; i < polled.size(); ++i) {
            if (polled[i].fd < 0 || polled[i].revents == 0) continue;

            const ssize_t count = read(polled[i].fd, buffer.data(), buffer.size());
            if (count < 0) {
                if (errno == EINTR) continue;

                throw StepStartError(what + errorText(errno));
            }

            if (count == 0) {
                polled[i].fd = -1;
            } else {
                texts[i]->append(buffer.data(), static_cast<std::size_t>(count));
            }
        }
    }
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

    Pipe report = makePipe();

    const IgnoreInterrupts ignore_interrupts;

    const pid_t pid = fork();
    if (pid < 0) throw StepStartError("cannot start a process: " + errorText(errno));

    if (pid == 0) {
        restoreInterrupts();
        execChild(folder.c_str(), argv.data(), envp.data(), report.write_end.get());
    }

    report.write_end.close();

    ChildError failure{};
    const bool failed = readChildError(report.read_end.get(), failure);
    const int status = waitFor(pid, "the step");

    if (failed) throw startError(failure, arguments[0], folder);

    return resultOf(status);
}

std::optional<std::filesystem::path> findOnPath(std::string_view name) {
    const char *path = getenv("PATH");
    if (path == nullptr) return std::nullopt;

    std::string_view rest = path;
    while (!rest.empty()) {
        const std::size_t end = rest.find(':');
        const std::string_view folder = rest.substr(0, end);
        rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
        if (folder.empty()) continue;

        std::error_code error;
        const std::filesystem::path file = std::filesystem::absolute(std::filesystem::path(folder) / name, error);
        if (error) continue;

        if (std::filesystem::is_regular_file(file, error) && access(file.c_str(), X_OK) == 0) return file;
    }

    return std::nullopt;
}

CapturedResult runCaptured(const std::filesystem::path &program, std::span<const std::string> args,
                           const std::filesystem::path &cwd) {
    // Everything the child needs is built here, so it doesn't allocate.
    std::vector<std::string> arguments = {program.string()};
    arguments.insert(arguments.end(), args.begin(), args.end());
    std::vector<char *> argv = pointersTo(arguments);
    const std::string folder = cwd.string();

    FileDescriptor input = openEmptyInput();
    Pipe out_pipe = makePipe();
    Pipe err_pipe = makePipe();
    Pipe report = makePipe();

    const pid_t pid = fork();
    if (pid < 0) throw StepStartError("cannot start a process: " + errorText(errno));

    if (pid == 0) {
        const int report_fd = report.write_end.get();
        redirect(input.get(), STDIN_FILENO, report_fd);
        redirect(out_pipe.write_end.get(), STDOUT_FILENO, report_fd);
        redirect(err_pipe.write_end.get(), STDERR_FILENO, report_fd);
        execChild(folder.c_str(), argv.data(), environ, report_fd);
    }

    input.close();
    out_pipe.write_end.close();
    err_pipe.write_end.close();
    report.write_end.close();

    ChildError failure{};
    if (readChildError(report.read_end.get(), failure)) {
        waitFor(pid, arguments[0]);
        throw startError(failure, arguments[0], folder);
    }

    CapturedResult result{};
    try {
        readBoth(out_pipe, err_pipe, result);
    } catch (...) {
        // Nobody reads its output any more, so don't leave it running.
        kill(pid, SIGKILL);
        waitpid(pid, nullptr, 0);
        throw;
    }

    const int status = waitFor(pid, arguments[0]);
    result.exit_code = WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WEXITSTATUS(status);

    return result;
}

}  // namespace notch
