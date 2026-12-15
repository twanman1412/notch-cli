# Plan: Run Targets

- **Spec:** [0002](../specs/0002-run-targets.md)
- **Branch:** `feat/run-targets`
- **Status:** In progress

## Tree

```
core ─┬─► A run order ─────────────────────┐
      ├─► B process support ─┬─► C POSIX ──┼─► E runner ─┐
      │                      └─► D Windows │             ├─► integration
      └─► F `run` subcommand ──────────────┴─────────────┘
```

E needs A and C. D is verified only on Windows CI, so E does not wait for it.
Integration needs every task.

## Core contract

- **Files:**
  - `src/notch/cli.h`: add `kExitTargetFailed = 1` and `kExitInterrupted = 130`,
    and update `run`'s comment to name them and the `run` subcommand.
  - `src/notch/process.h`: exactly as in the spec's Contract (`ShellKind`, `Shell`,
    `findShell`, `StepResult`, `StepStartError`, `runStep`), with no platform types.
  - `src/notch/runner.h`: exactly as in the spec's Contract (`runOrder`, `runTargets`).
  - `src/notch/process_support.h`: internal, platform-neutral helpers that both
    process implementations use, so they can be tested on every platform:
    ```cpp
    // env laid over base: an override replaces the base entry with the same
    // name, compared ignoring ASCII case when ignore_case is true (Windows),
    // and keeps the override's spelling. Entries are "NAME=value".
    std::vector<std::string> mergeEnvironment(std::span<const std::string> base,
                                              const std::map<std::string, std::string> &env,
                                              bool ignore_case);

    // The UTF-8 command line CreateProcessW gets for step:
    // kSh:  "<program>" -c <step quoted by the CommandLineToArgvW rules>
    // kCmd: "<program>" /d /s /c "<step>"
    std::string windowsCommandLine(const Shell &shell, std::string_view step);
    ```
  - Stubs that throw `std::logic_error("not implemented: <function>")`:
    `src/notch/run_order.cc` (`runOrder`), `src/notch/runner.cc` (`runTargets`),
    `src/notch/process_support.cc`, `src/notch/process_posix.cc` and
    `src/notch/process_windows.cc` (`findShell`, `runStep`).
  - `CMakeLists.txt`: add `run_order.cc`, `runner.cc` and `process_support.cc` to
    `notch_core`, plus `process_windows.cc` under `if(WIN32)` and `process_posix.cc`
    otherwise.
  - `tests/CMakeLists.txt`: register `run_order_test.cc`, `process_support_test.cc`,
    `runner_test.cc`, `run_command_test.cc` and `run_end_to_end_test.cc` on every
    platform. Register `process_test.cc` only when `NOT WIN32` and
    `process_windows_test.cc` only when `WIN32`. Add
    `target_compile_definitions(notch_tests PRIVATE NOTCH_BINARY="$<TARGET_FILE:notch>")`
    and `add_dependencies(notch_tests notch)`. Each new test file starts as a
    placeholder that compiles and holds no tests.
- **Verify:** `make build && make test` (the existing tests pass and nothing calls
  a stub); `make lint`.
- [x] Done

## Tasks

### A. Run order

- **Needs:** core
- **Owns:** `src/notch/run_order.cc`, `tests/run_order_test.cc`
- **Brief:** Implement `runOrder` from `runner.h`. Do a depth-first walk: for each
  named Target in command-line order, visit its `depends_on` in order, then append
  the Target itself. Keep a visited set, so a Target appears at most once, even
  when it is named twice or reached through several Dependencies. spec 0001's
  loader already rejects cycles and unknown Dependencies, and the caller has
  checked the names. So assume a valid Project, and don't re-validate. The tests
  build `Project` values in memory and cover every Run-order acceptance criterion:
  no Dependencies; `c → [a, b]` gives `a b c`; the diamond `d → [b, c]` with
  `b, c → a` gives `a b c d`; `x y` and `y x`; `a a`; and `b a` with `b → a`
  gives `a b`.
- **Verify:** `make build && ctest --test-dir build/debug -R RunOrder`
- [x] Done

### B. Process support

- **Needs:** core
- **Owns:** `src/notch/process_support.cc`, `tests/process_support_test.cc`
- **Brief:** Implement `mergeEnvironment` and `windowsCommandLine` as pure
  functions, compiled and tested on every platform.
  - `mergeEnvironment`: an override replaces the base entry with the same name
    (ignoring case when `ignore_case` is set, e.g. `Path` vs `PATH`). Any other
    base entry passes through unchanged, and new names are appended. A base
    entry without `=`, or one starting with `=` (Windows keeps `=C:=C:\` entries),
    is kept as is.
  - `windowsCommandLine`: quote `program` as the first token. For `kSh`, quote
    the Step as one argv element by the CommandLineToArgvW rules: wrap it in
    `"`, escape each `"` as `\"`, and double the backslashes that come before
    a `"` or before the closing quote. For `kCmd`, emit
    `/d /s /c "<step>"` with the Step unchanged, since `/s` strips the outer
    quotes.
  - Tests cover: an empty Step; spaces; embedded quotes; trailing backslashes;
    `a\"b`; a program path with spaces; case-insensitive replacement keeping
    the override's spelling; and case-sensitive replacement keeping both `Path`
    and `PATH`.
- **Verify:** `make build && ctest --test-dir build/debug -R ProcessSupport`
- [x] Done

### C. POSIX process layer

- **Needs:** core, B
- **Owns:** `src/notch/process_posix.cc`, `tests/process_test.cc`
- **Brief:** Implement `findShell` (`{kSh, "/bin/sh"}`) and `runStep` for Linux
  and macOS, following ADR 0002.
  - Before forking, build `argv` (`/bin/sh -c <step>`) and `envp` from `environ`
    through `mergeEnvironment(..., false)`, so the child does not allocate.
  - Before forking, set SIGINT and SIGQUIT to `SIG_IGN` with `sigaction`, saving
    the old actions.
  - In the child: reset SIGINT and SIGQUIT to `SIG_DFL`, then `chdir(cwd)` and
    `execve`.
  - Report a failed `chdir` or `execve` to the parent through a `pipe2`/`O_CLOEXEC`
    pipe (write `errno`, then `_exit(127)`). In the parent, read the pipe. If an
    errno arrives, reap the child and throw `StepStartError` with
    `std::strerror` text that names `cwd` for a `chdir` failure.
  - A failed `fork` or `pipe` also throws `StepStartError`.
  - `waitpid`, retrying on `EINTR`. Restore the saved signal actions on every
    path (RAII guard).
  - Map the status: `WIFEXITED` gives `{kExited, code}`, a SIGINT death gives
    `{kInterrupted, 0}`, and any other signal gives `{kSignaled, sig}`.
  - Tests use a `TempDir`. Steps write to files there for checks: `exit 3`; the
    `pwd` check of `cwd`; env override and pass-through (set the variable with
    `setenv` in the test); `kill -TERM $$` gives `kSignaled` with 15;
    `kill -INT $$` gives `kInterrupted`, and the test process survives;
    `exit 130` gives `kExited` with 130; a missing `cwd` throws `StepStartError`.
- **Verify:** `make build && ctest --test-dir build/debug -R 'ProcessTest'`
- [x] Done

### D. Windows process layer

- **Needs:** core, B
- **Owns:** `src/notch/process_windows.cc`, `tests/process_windows_test.cc`
- **Brief:** Implement `findShell` and `runStep` with `CreateProcessW`,
  following ADR 0002.
  - `findShell`: search each `PATH` entry, in order, for `sh.exe`. The first hit,
    made absolute, gives `kSh`. Otherwise use `GetSystemDirectoryW` +
    `\cmd.exe` as `kCmd`.
  - `runStep`:
    - Build the command line with `windowsCommandLine`, converting UTF-8 to UTF-16
      (`MultiByteToWideChar`).
    - Build the environment block from `GetEnvironmentStringsW`, through
      `mergeEnvironment(..., true)`, sorted, with `CREATE_UNICODE_ENVIRONMENT`.
    - Pass `cwd` as `lpCurrentDirectory`, with handles inherited (no `STARTUPINFO`
      std handles override).
  - While waiting (`WaitForSingleObject`, then `GetExitCodeProcess`), install a
    `SetConsoleCtrlHandler` that returns `TRUE` for `CTRL_C_EVENT` and
    `CTRL_BREAK_EVENT`. Remove it on every path.
  - Exit code `STATUS_CONTROL_C_EXIT` (`0xC000013A`) gives `kInterrupted`. Any
    other code gives `kExited` (as `int`).
  - A failed `CreateProcessW` (e.g. a missing `cwd`) throws `StepStartError`
    with the `FormatMessageW` text.
  - No `<windows.h>` in any header; define `NOMINMAX` and `WIN32_LEAN_AND_MEAN`.
  - Tests:
    - `findShell` returns `kCmd` when `PATH` is set, for the test, to the system
      folder only.
    - Under that cmd shell: `echo ok > out.txt` writes `ok`; `exit /b 3` gives
      `kExited` with 3; `cd > out.txt` in `cwd` prints the folder; an env
      override is matched ignoring case.
    - A missing `cwd` throws.
    - If `sh.exe` is on the real `PATH`, `findShell` returns `kSh` and
      `test -n "a" && echo ok > out.txt` works; otherwise `GTEST_SKIP`.
- **Verify:** the `build-test` job on `windows-latest` in CI (`make build && make test`).
  This code does not compile locally on Linux.
- [x] Done

### E. Runner

- **Needs:** core, A, C
- **Owns:** `src/notch/runner.cc`, `tests/runner_test.cc`
- **Brief:** Implement `runTargets`.
  - For each Target in `runOrder(project, targets)`, and for each Step with its
    1-based number `n`:
    - Write `> <target>: <step>\n` to `log`, exactly as written, and flush it.
    - Call `runStep(shell, step, project.root / target.cwd, target.env)`.
      An empty `cwd` gives the root.
  - Stop at the first Step that does not exit 0, and write one line to `log`:
    - `kExited` with a non-zero code:
      `notch: target '<t>' failed: step <n> exited with <code>` (return `kExitTargetFailed`)
    - `kSignaled`:
      `notch: target '<t>' failed: step <n> was killed by signal <sig>` (return `kExitTargetFailed`)
    - `StepStartError`:
      `notch: target '<t>' failed: cannot run step <n>: <what()>` (return `kExitTargetFailed`)
    - `kInterrupted`: `notch: interrupted` (return `kExitInterrupted`)
  - If every Step succeeds, return `kExitOk` and write nothing more.
  - Tests use the real `runOrder`, `findShell` and `runStep`, with an in-memory
    `Project` whose `root` is a `TempDir`. Steps append to files there
    (`echo a >> order.txt`), so the tests can check order and that nothing ran
    after a failure.
  - Cover:
    - the exact log text for each outcome above
    - a failing Dependency stops the dependant and every later Target
    - a `cwd` created by an earlier Target's Step
    - a missing `cwd`, with earlier Targets having run
    - `exit 130` gives exit 1
  - Skip the sh-syntax tests with `GTEST_SKIP` when `findShell().kind == kCmd`.
- **Verify:** `make build && ctest --test-dir build/debug -R Runner`
- [x] Done

### F. The `run` subcommand

- **Needs:** core
- **Owns:** `src/notch/cli.cc`, `tests/run_command_test.cc`
- **Brief:** Add `run` to `notch::run` in `cli.cc`, and add the line
  `  run <target>...     run targets and their dependencies` to `kUsage`.
  - Check in the spec's order:
    1. **Arguments.** No names prints
       `run needs at least one target` through `usageError`. An argument
       starting with `-` prints `run takes only target names, got '<arg>'`.
       Both exit 2.
    2. **Project.** Load the Project exactly as `runProject` does (factor the
       find-and-load part, with its not-found message and diagnostics, into a
       helper both use). Exit 3.
    3. **Target names.** Print `notch: unknown target '<name>'` for each unknown
       name, in order and without repeats, with no usage. Exit 2.
    4. **Run.** Return `runTargets(project, names, findShell(), err)`.
  - Flush `out` before running, so nothing buffered interleaves with Step output.
  - Tests through `run` (copy the `Result`/`runNotch` helper from
    `project_command_test.cc`) cover checks 1–3 and their order:
    - no names, even with no `notch.toml` anywhere (use `ScopedCurrentPath` into
      a `TempDir` that holds `.git`)
    - `-x`
    - no Project file, and an invalid Project file
    - `nope build nope other` prints exactly two lines and leaves the Step's
      marker file absent
    - `--help` lists `run`
  - None of these tests reaches `runTargets`.
- **Verify:** `make build && ctest --test-dir build/debug -R RunCommand`
- [x] Done

## Integration

- **Wires:** nothing new. `main.cc` already passes `std::cerr` as `err`, and F
  calls `runTargets` and `findShell`. Add `tests/run_end_to_end_test.cc`, which
  proves the remaining acceptance criteria in two ways:
  - **In process,** through `notch::run`, with Steps writing marker files:
    - `-f other/notch.toml run a` runs in that file's folder.
    - `pwd` without `cwd` gives the root, even from a subfolder
      (`ScopedCurrentPath`).
    - `out` stays empty, and `err` holds only `>` lines on success.
  - **Through the binary,** using `runStep(findShell(), …)` to run
    `NOTCH_BINARY` with shell redirections into a `TempDir`:
    - `echo hi | "<notch>" run cat-target > out.txt 2> err.txt` gives `hi` in
      `out.txt`.
    - `echo 1` and `echo 2` land on stdout in order, and `>` lines land only in
      `err.txt`.
    - `kill -INT $$` gives exit 130 and `notch: interrupted` (Unix only).
  - Update `docs/specs/README.md` and the spec's status to `Implemented`, and
    tick its acceptance criteria.
- **Verify:**
  - `make build && make test && make lint`, which proves every criterion above
    through A–F and the end-to-end tests.
  - `make dev ARGS="run nope"` exits 2.
  - `cd src && ../build/debug/notch run <target>` in a scratch Project shows the
    `>` echo live.
  - Windows CI green proves the `sh.exe` and `cmd.exe` criteria (D).
- [x] Done

## Deviations

- **Core:** `ShellKind` and `StepResult::End` are written one enumerator per line
  with a trailing comma, not on one line as in the spec, so clang-format keeps
  them stable. The names and values are unchanged.
- **B:** with `ignore_case`, an override replaces every base entry that matches
  it (e.g. both `Path` and `PATH`) and appears once, where the first match was.
  The spec does not say; record it in its Decisions.
- **C:** uses `pipe()` plus `fcntl(FD_CLOEXEC)` instead of `pipe2(O_CLOEXEC)`,
  since macOS has no `pipe2`. The race with a concurrent fork cannot occur, as
  notch is single-threaded. A `waitpid` error other than `EINTR` also throws
  `StepStartError`. Error texts: `<cwd>: <strerror>` for `chdir`,
  `<program>: <strerror>` for `execve`.
- **D:** verified by Windows CI on a03b23e, after the user's fixes 17913c6
  (MSVC C4702, Windows skips) and a03b23e (CRLF in stderr). Beyond the plan: `findShell` throws `std::runtime_error` if the system
  folder cannot be read; `runStep` throws `std::runtime_error` if waiting or
  reading the exit code fails, and passes `nullptr` as the folder when `cwd`
  is empty; a missing `cwd` prefixes the error with `<cwd>: `. An extra test
  expects `exit /b -1073741510` to give `kInterrupted`.
- **Integration:** `make dev ARGS="run nope"` exits 3, not 2, in this repo,
  because it has no `notch.toml` and the Project is checked before the names,
  as the spec orders. In a scratch Project, `run nope` exits 2. The two
  Windows-only acceptance criteria stay open until Windows CI passes.
