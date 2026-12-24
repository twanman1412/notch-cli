# 0002. Run Targets

- **Status:** Implemented
- **Date:** 2026-12-15

## Problem

[Spec 0001](0001-project-file.md) lets a developer declare Targets in
`notch.toml`, but notch can only print them. To build or test, a developer
still types the raw Steps by hand, or keeps a Makefile or `package.json`
scripts next to `notch.toml`. They also have to remember which Targets have
to run first. So the Project file describes the Project without being able to
drive it, and the promise that notch runs any repository's Targets the same way
isn't kept.

This hurts developers who move between repositories, and CI jobs, which need
a single command whose exit code says whether the work succeeded.

## Behaviour

`notch run <target>...` loads the Project, works out the **Run order**, and
runs each Target's Steps in turn, from anywhere inside the Project.

With the example Project file from spec 0001:

```
$ cd notch/src && notch run test
> build: cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug
-- Configuring done
…
> build: cmake --build build/debug
…
> test: ctest --test-dir build/debug --output-on-failure
…
100% tests passed, 0 tests failed out of 42
$ echo $?
0
```

**Run order.** Every named Target runs after its Dependencies, which run
before it depth-first, in `depends_on` order. The named Targets run in the
order given on the command line. Every Target runs at most once per
invocation, even when several Targets depend on it or it is named twice.
`notch run test test:unit` runs `build`, `test`, `test:unit`. Targets run one
at a time.

**Steps.** Each Step runs through the **Shell** with stdin, stdout and stderr
inherited from notch, so colours, progress bars and prompts work. Before each
Step, notch prints `> <target>: <step>` on stderr, so stdout carries only the
Steps' own output. A Step runs in the Project root joined with the Target's
`cwd`. Its environment is notch's own, plus the Target's `env` entries, which
replace any inherited variables with the same names.

**Shell.** On Linux and macOS a Step runs as `/bin/sh -c <step>`. On Windows
it runs as `sh.exe -c <step>` when `sh.exe` is on the `PATH`, for example
from Git for Windows or MSYS2. Otherwise it runs as `cmd.exe /d /s /c "<step>"`.
notch picks the Shell once per invocation.

**Failure.** The first Step that exits with a non-zero code stops the run.
Nothing after it runs, and notch exits 1:

```
$ notch run test
> build: cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug
…
> build: cmake --build build/debug
…
notch: target 'build' failed: step 2 exited with 1
$ echo $?
1
```

**Interrupt.** Ctrl-C reaches the running Step directly. notch waits for that
Step to end and then runs nothing more. If the Step was ended by the interrupt
(SIGINT on Unix, `STATUS_CONTROL_C_EXIT` on Windows; see Decisions for
`sh.exe`), notch prints `notch: interrupted` and exits 130.

**Bad command lines.** notch checks the command line before it loads the
Project, and checks the Target names before anything runs:

```
$ notch run bulid tset
notch: unknown target 'bulid'
notch: unknown target 'tset'
$ echo $?
2
```

## Out of scope

- Passing extra arguments on to a Target (`notch run test -- --filter=x`).
  Anything after `run` is a Target name, and `--` is kept free for a later spec.
- Running Targets in parallel, and continuing after a failure.
- Skipping Dependencies (`--no-deps`), dry runs, and listing the Run order
  without running it.
- Caching or skipping Targets whose inputs haven't changed.
- Capturing, prefixing or logging Step output. Output goes straight to the
  terminal.
- Choosing the Shell in `notch.toml` or through an environment variable, and
  looking for `sh.exe` anywhere but the `PATH`.
- Adding variables such as `NOTCH_PROJECT_ROOT` to a Step's environment, and
  expanding variables in `cwd` or `env` (the Shell still expands them inside
  a Step).
- Spelling suggestions for unknown Targets, a default Target, and a bare
  `notch <target>` shorthand.
- Timeouts for Steps.

## Contract

### Command line

```
Usage: notch [--help] [--version] [-f|--file <path>] <subcommand>

Subcommands:
  project             print the Project as notch understands it
  run <target>...     run targets and their dependencies
```

- `notch run` takes one or more Target names. `--file` works as for
  `notch project`.
- New exit codes in `src/notch/cli.h`: `kExitTargetFailed = 1` and
  `kExitInterrupted = 130`.
- `notch run` checks, in this order, and stops at the first that fails:
  1. **Arguments.** With no Target names it prints
     `notch: run needs at least one target`, then usage, and exits 2. An
     argument that starts with `-` makes it print
     `notch: run takes only target names, got '<arg>'`, then usage, and exit 2.
  2. **Project.** The Project is loaded as in spec 0001. Any Project file
     problem prints its diagnostics and exits 3.
  3. **Target names.** For each name that isn't a Target of the Project, in
     command-line order and without repeats, it prints
     `notch: unknown target '<name>'`. It then exits 2 without running
     anything and without printing usage.
  4. **Run.** It runs the Run order.

### Messages

All of them go to stderr. notch prints nothing on stdout during `notch run`.

| When                                    | Line                                                          | Exit |
|-----------------------------------------|---------------------------------------------------------------|------|
| before each Step                        | `> <target>: <step>` (the Step exactly as written)            | —    |
| Step exits non-zero                     | `notch: target '<target>' failed: step <n> exited with <code>` | 1    |
| Step killed by a signal other than SIGINT (Unix) | `notch: target '<target>' failed: step <n> was killed by signal <number>` | 1 |
| Step can't be started (e.g. its `cwd` doesn't exist) | `notch: target '<target>' failed: cannot run step <n>: <reason>` | 1 |
| Step ended by an interrupt              | `notch: interrupted`                                          | 130  |
| every Step succeeded                    | nothing more                                                  | 0    |

`<n>` counts a Target's Steps from 1. `<code>` is the exit code in decimal.

### C++ interface: `src/notch/runner.h` (public)

```cpp
namespace notch {

// The Run order for running targets: each Target's Dependencies, depth-first
// in depends_on order, before the Target itself; the named Targets in the
// order given; every Target at most once. Every name in targets must be a
// key of project.targets.
std::vector<std::string> runOrder(const Project &project, std::span<const std::string> targets);

// Runs every Target in runOrder(project, targets), each of its Steps in order
// through shell, in project.root / target.cwd, with target.env merged into
// notch's environment. Writes the echo and failure lines of spec 0002 to log.
// Returns kExitOk, kExitTargetFailed or kExitInterrupted. A Step that runStep
// can't run is logged and returned as kExitTargetFailed, so nothing escapes
// but std::bad_alloc.
int runTargets(const Project &project, std::span<const std::string> targets,
               const Shell &shell, std::ostream &log);

}  // namespace notch
```

### C++ interface: `src/notch/process.h` (public, since `runTargets` takes a `Shell`)

```cpp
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

// Thrown by runStep when the process can't be started or waited for, and by
// findShell when no Shell can be found. what() is the reason.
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

}  // namespace notch
```

No platform type (`pid_t`, `HANDLE`) appears in either header
([ADR 0002](../adr/0002-start-step-processes-with-own-platform-layer.md)).

## Decisions

- **An explicit `run` subcommand.** A Target name can never clash with
  a subcommand that comes later (`release`). Bare `notch <target>` is
  left out.
- **sh first, even on Windows.** The same Steps then work on every platform
  where `sh` exists. `cmd.exe` is only a fallback for Windows machines
  without it. notch looks for `sh.exe` only on the `PATH`, to stay predictable.
  On Unix, `/bin/sh` is used by absolute path, since POSIX guarantees it.
- **Sequential, depth-first, each Target once.** That ordering is
  deterministic and easy to predict from the file. Parallel runs are left for
  later.
- **Stop at the first failure, exit 1.** notch doesn't pass on the Step's own
  exit code. A Step exiting 2 or 3 would otherwise look like a usage error or
  a Project file problem. The failure line names the Target, the Step and the
  code.
- **Exit 130 on interrupt**, the shell convention (128 + SIGINT). Only a Step
  ended *by* the interrupt counts. A Step that catches Ctrl-C and exits with
  a code of its own, even 130, is an ordinary failure (exit 1).
- **Ctrl-C under `sh.exe` on Windows is a failure.** A Step that `sh.exe`
  runs and that SIGINT kills, as Ctrl-C does, doesn't end with
  `STATUS_CONTROL_C_EXIT`, so notch can't tell it was interrupted. It reports
  the Step as failed and exits 1. Only `cmd.exe` Steps and native programs
  that exit with `STATUS_CONTROL_C_EXIT` give `notch: interrupted` and exit 130.
- **An unknown Target is a usage error (exit 2).** The Project file is fine;
  the argument is wrong. Every unknown name is reported before anything runs.
  No spelling hints.
- **Echo on stderr.** `notch run x > out.txt` then captures only the Steps'
  output.
- **Environment: inherit and override.** Nothing else is added. On Windows,
  where variable names ignore case, a Target `env` key replaces the inherited
  variable whose name matches it ignoring case. If several inherited names
  match (`Path` and `PATH`), the override replaces them all and appears once.
- **Any Step that can't be run is a failed Step.** A process that can't be
  started, waited for, or whose exit code can't be read throws
  `StepStartError`, which gives `cannot run step <n>: <reason>` and exit 1.
  If no Shell can be found at all (Windows can't read its system folder),
  `notch run` prints `notch: <reason>` and exits 1. An uncaught exception
  would abort notch, which on Windows exits 3, as a Project file problem does.
- **A missing `cwd` is a failure at run time**, not a load error. An earlier
  Target may create it (spec 0001).
- **Notch's own process layer**, not a library or `std::system`
  ([ADR 0002](../adr/0002-start-step-processes-with-own-platform-layer.md)).
- **Assumption:** a Step's text goes to the Shell as one argument, unchanged.
  notch doesn't split, quote or expand it, apart from the quoting Windows
  needs to pass it as one argument.

## Acceptance criteria

Command line:

- [x] `notch run` with no Target names prints `notch: run needs at least one target` and usage on stderr, and exits 2, even when no `notch.toml` can be found.
- [x] `notch run -x` prints `notch: run takes only target names, got '-x'` and usage, and exits 2.
- [x] `notch run build` with no `notch.toml` found prints the spec 0001 not-found error and exits 3. With an invalid `notch.toml` it prints the diagnostics and exits 3.
- [x] `notch run nope` prints `notch: unknown target 'nope'` and exits 2.
- [x] `notch run nope build nope other` prints one line for `nope` and one for `other`, in that order, runs nothing (no `>` line, no Step side effect), and exits 2.
- [x] `notch -f other/notch.toml run a` runs Target `a` of that file, in that file's folder.
- [x] `notch --help` lists the `run` subcommand.

Run order:

- [x] A Target with no Dependencies and one Step runs that Step once and exits 0.
- [x] A Target with Steps `["echo 1", "echo 2"]` prints `1` then `2` on stdout.
- [x] With `c` depending on `["a", "b"]`, `notch run c` runs `a`, `b`, `c` in that order.
- [x] With `d` depending on `["b", "c"]`, and both `b` and `c` depending on `a`, `notch run d` runs `a` exactly once: `a`, `b`, `c`, `d`.
- [x] `notch run x y` runs `x` before `y`. `notch run y x` runs `y` before `x`.
- [x] `notch run a a` runs `a` once.
- [x] `notch run b a`, with `b` depending on `a`, runs `a`, `b`: `a` doesn't run again.
- [x] `runOrder` returns the orders above without running anything.

Steps:

- [x] Before each Step, stderr gets `> <target>: <step>` exactly, and stdout gets none of notch's own lines.
- [x] A Step `pwd` (or `cd` under `cmd.exe`) in a Target with `cwd = "sub"` prints `<root>/sub`. Without `cwd` it prints the Project root, even when notch was started in a subfolder.
- [x] With `env = { NOTCH_T = "x" }`, a Step that prints `$NOTCH_T` prints `x`. An inherited variable that is not in `env` reaches the Step unchanged. An inherited `NOTCH_T=y` is replaced by `x`.
- [x] A Step can read from notch's stdin (`echo hi | notch run cat-target` prints `hi`).
- [x] A Step that uses sh syntax (`test -n "a" && echo ok`) works on Linux and macOS. On Windows it works when `sh.exe` is on the `PATH`.
- [x] On Windows with no `sh.exe` on the `PATH`, `findShell` returns `cmd.exe` and a Step `echo ok` prints `ok`.

Failure and interrupt:

- [x] With Steps `["exit 3", "echo never"]`, `notch run t` prints `notch: target 't' failed: step 1 exited with 3`, never prints `never`, and exits 1.
- [x] When a Dependency fails, the dependant Target and every later Target in the Run order don't run.
- [x] A Target whose `cwd` folder doesn't exist fails with `notch: target '<t>' failed: cannot run step 1: …` and exits 1. Earlier Targets have already run.
- [x] A Target whose `cwd` folder is created by a Dependency's Step runs in it successfully.
- [x] On Unix, a Step `kill -TERM $$` makes notch print `… step 1 was killed by signal 15` and exit 1.
- [x] On Unix, a Step `kill -INT $$` makes notch print `notch: interrupted`, run nothing further, and exit 130.
- [x] A Step that exits 130 by itself (`exit 130`) is reported as `step 1 exited with 130`, and notch exits 1.
- [x] Every Step succeeding exits 0, and stderr holds only the `>` lines.
