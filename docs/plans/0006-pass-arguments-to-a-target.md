# Plan: Pass arguments to a Target

- **Spec:** [0006](../specs/0006-pass-arguments-to-a-target.md)
- **Branch:** `feat/target-arguments`
- **Status:** In progress

## Tree

```
core ─┬─► A. quoting ──────┐
      ├─► B. runner ───────┤
      ├─► C. command line ─┼─► integration
      └─► D. dev Target ───┘
```

## Core contract

- **Files:**
  - `src/notch/target_arguments.h`: `canPassArgument` and `appendArguments`,
    declared and commented as in the spec's Contract, with an include guard and
    the "Internal to notch_core" note that `process_support.h` has.
  - `src/notch/target_arguments.cc`: stubs. `canPassArgument` returns true.
    `appendArguments` returns `step` when `args` is empty, and otherwise `step`
    followed by a space and each argument, without trimming or quoting. That is
    already right for arguments that stay bare, so B can test against it. Owned
    by A afterwards.
  - `src/notch/runner.h`: `runTargets` gains `std::span<const std::string> args`
    directly after `targets`. Its comment states the spec's precondition (exactly
    one name when `args` isn't empty) and that the named Target's last Step runs
    with them.
  - `src/notch/runner.cc`: takes the parameter and ignores it, without a warning.
    Owned by B afterwards.
  - `src/notch/cli.cc`: passes `{}` as `args`. Owned by C afterwards.
  - `tests/runner_test.cc`: `runNamed` gains `const Names &args = {}` and passes
    it on. Owned by B afterwards.
  - `tests/target_arguments_test.cc`: one test, that no arguments leave the Step
    unchanged. Owned by A afterwards.
  - `tests/print_arguments.cc`: a finished helper program,
    `print_arguments <file> <arg>...`. It writes every `<arg>` to `<file>` in
    binary mode, each followed by a NUL byte, and exits 0; without `<file>`, or
    when it can't write, it exits 1. Unlike `printf`, it also works under `cmd.exe`,
    and it keeps empty arguments and line breaks apart.
  - `CMakeLists.txt`: adds `target_arguments.cc` to `notch_core`.
  - `tests/CMakeLists.txt`: adds `target_arguments_test.cc` to `notch_tests`,
    builds `print_arguments` (linking `notch_warnings`), makes `notch_tests`
    depend on it, and defines `PRINT_ARGUMENTS_BINARY` as `NOTCH_BINARY` is.
- **Verify:** `notch run test && notch run lint`
- [ ] Done

## Tasks

### A. Arguments are quoted for each Shell

- **Needs:** core
- **Owns:** `src/notch/target_arguments.cc`, `tests/target_arguments_test.cc`
- **Brief:** Implement both functions from the spec's "The Step that runs" table
  and `target_arguments.h`. `kSh`: bare or single-quoted, `'` as `'\''`.
  `kCmd`: bare or double-quoted, with only the backslashes directly before the
  closing quote doubled. The bare sets differ: `= , % +` are bare for `kSh`, but
  of those only `+` is for `kCmd`, and only `kCmd` has `\`. Character checks are
  ASCII only and must not depend on the locale, so every byte of a UTF-8
  character forces quotes. With arguments, trim the Step's trailing whitespace
  (the set is in the spec's Decisions); without, return it untouched, trailing
  whitespace included. `canPassArgument` is false only for `kCmd` with `"`, `%`,
  CR or LF.
  Both functions take the `ShellKind`, so test both kinds on every platform by
  comparing text: empty; `--a=1` (bare for `kSh`, quoted for `kCmd`); `a b`;
  `it's`; `"`; `$HOME`; `*`; `;`; `\`; a line break; `a&b`; `C:\my dir\`
  (gives `"C:\my dir\\"`); `C:\dir\` (bare for `kCmd`); a non-ASCII argument;
  several arguments in order; Steps ending in spaces, `\n` and `\r\n`.
- **Verify:** `notch run build && ./build/debug/tests/notch_tests --gtest_filter='TargetArguments*' && notch run lint`
- [ ] Done

### B. The named Target's last Step runs with the arguments

- **Needs:** core
- **Owns:** `src/notch/runner.cc`, `tests/runner_test.cc`
- **Brief:** Make `runTargets` pass `args` to the named Target only
  (`targets.front()` when `args` isn't empty), and `runTarget` build its last
  Step with `appendArguments(shell.kind, step, args)`. The echo and `runStep` get
  that same text. Dependencies and earlier Steps run as written, and so does
  everything when `args` is empty. Failure lines and exit codes don't change.
  The core's `appendArguments` may still be a stub that doesn't quote, so use only
  bare arguments in tests, such as `x` and `--a=1`. Cover: one argument and several
  reach the last Step in order; a Target with two Steps and a Dependency, where
  only the last Step gets them; the exact echo lines; a last Step that fails with
  arguments gives `kExitTargetFailed` and spec 0002's failure line with the right
  Step number. `echo > out.txt` as a Step records its arguments, because `sh` takes
  words after a redirection as arguments.
- **Verify:** `notch run build && ./build/debug/tests/notch_tests --gtest_filter='RunnerTest.*' && notch run lint`
- [ ] Done

### C. `notch run` accepts `-- <arg>...`

- **Needs:** core
- **Owns:** `src/notch/cli.cc`, `src/notch/cli.h`, `tests/run_command_test.cc`, `tests/cli_test.cc`
- **Brief:** In `runRun`, split what follows `run` at the first `--`: names before
  it, Target arguments after it. Make the spec's checks 1 to 7 in table order, with
  its exact messages. Checks 1 to 3 print usage and come before the Project
  loads; 5 and 7 print no usage. Check 3 counts names as typed. Check 7 comes after
  the Shell is found and before anything runs: the first argument for which
  `canPassArgument` is false exits `kExitUsage`. Pass the arguments to `runTargets`.
  Change `kUsage` to the spec's three `run` lines, and update the comments in
  `cli.h` (`run`, `kExitUsage`) and on `runRun`.
  Two tests in `run_command_test.cc` expect the old `run takes only target names`
  message, one of them for `run build -- nope`, which is now valid: replace them.
  The help test there expects the old usage. Cover: `run`, `run --` and `run -- x`;
  `run a b -- x` and `run a a -- x` without a Project file; `run -x` and
  `run dev --version`; check 2 before check 3 (`run a -x -- y`); `run nope -- x`;
  `run build --` and `run a b --` run as without `--`; options after `--`, such as
  `--help` and `-f`, aren't read by notch; the help text.
  Don't test here that arguments reach the Step, or check 7: the runner and
  quoting may still be stubs, so integration tests both.
- **Verify:** `notch run build && ./build/debug/tests/notch_tests --gtest_filter='RunCommandTest.*:CliTest.*' && notch run lint`
- [ ] Done

### D. This repository has a `dev` Target

- **Needs:** core
- **Owns:** `notch.toml`, `AGENTS.md`, `README.md`
- **Brief:** Add the spec's `[targets.dev]` to `notch.toml`; don't touch the
  Version. Add `notch run dev` to the table in `AGENTS.md`, and replace the line
  below it about running the notch you just built: `notch run dev -- <arg>...`
  builds notch and runs it with those arguments; until a release has this feature,
  use `./build/debug/notch run dev -- <arg>...`. In `README.md`, use the Target in
  "Getting started" with the same caveat, and show in a sentence or two how to
  pass arguments to any Target after `--`.
- **Verify:** `notch project` lists `dev`, and `notch run dev` builds and prints notch's usage
- [ ] Done

## Integration

- **Wires:** nothing new: `cli.cc` already calls `runTargets`, which calls
  `appendArguments`. Adds the tests that need all of A, B and C to
  `tests/run_end_to_end_test.cc`. Then sets the spec to `Implemented`, in the
  spec and in `docs/specs/README.md`, and ticks its criteria.
- **Tests:** in process through `run`, with `print_arguments` in the Steps, each
  Step writing to its own file:
  - through `sh` (skipped when the Shell is `cmd.exe`): one argument and several;
    every argument in the spec's "arrive unchanged" list; a Target with two Steps
    and a Dependency; a Step ending in a line break; the echo of `--a=1`, `a b`,
    `it's` and an empty argument; a last Step that fails.
  - through `cmd.exe` (inside `#ifdef _WIN32`, with `PATH` set to an empty folder
    by `ScopedEnvironmentVariable`, so no `sh.exe` is found): `a b`, `a&b`,
    `C:\my dir\` and an empty argument arrive unchanged; an argument with each of
    `"`, `%`, CR and LF gives check 7's message and `kExitUsage`, and the
    Dependency's marker file doesn't exist.
- **Verify:**
  - Passing arguments, Command line: `notch run test && notch run lint`
  - The first criterion: `./build/debug/notch run dev -- --version` runs `build`,
    prints the built notch's Version and exits 0
  - `cmd.exe`: only the `windows-latest` CI job can check these, so they stay
    unticked until the branch is pushed, which needs the user's go-ahead
- [ ] Done

## Deviations

None yet.
