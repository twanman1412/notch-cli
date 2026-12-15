# 0002. Start Step processes with notch's own platform layer

- **Status:** Accepted
- **Date:** 2026-12-15

## Context

`notch run` starts one child process per Step ([spec 0002](../specs/0002-run-targets.md)).
Each child needs the Target's `cwd` and an environment with the Target's `env`
merged in, and it inherits notch's stdin, stdout and stderr. notch must also
read back the child's exit status, tell an exit from a death by signal, and
keep running through a Ctrl-C that the child receives. All of this has to work
on Linux, macOS and Windows, where CI runs, and with two shells: `sh` and, on
Windows without `sh.exe`, `cmd.exe`. Every Target run goes through this code,
so swapping it out later means reworking the runner and its tests.

## Decision

We write a small internal module that starts and waits for a process. It uses
`fork` and `execve` on Unix (with SIGINT and SIGQUIT ignored in notch while a
child runs, and reset to their defaults in the child) and `CreateProcessW` on
Windows (with a console control handler that ignores Ctrl-C in notch while a
child runs). One platform-neutral function, `runStep` in `src/notch/process.h`,
hides both, and no platform type appears in its header.

## Alternatives

- **reproc** (MIT, pinned through FetchContent like toml++): it would handle
  cwd, env and Windows argument quoting for us. It lost because notch needs
  exact control of signals and the console to report an interrupt as exit 130.
  reproc has its own policy on both, and we would have to fit around it, for a
  saving of only about 200 lines.
- **`std::system`**: it already runs `sh -c` or `cmd /c`. But it can't give a
  child its own cwd or env without changing notch's own process state, and it
  doesn't let notch choose `sh.exe` over `cmd.exe` on Windows.

## Consequences

- No new dependency. notch now owns platform code, and each platform's code is
  only exercised by CI on that platform.
- Windows argument quoting (`sh.exe -c <step>`, `cmd.exe /d /s /c "<step>"`)
  is ours to get right and to test.
- A later feature that needs pipes or parallel children (captured output,
  parallel Dependencies) extends this module instead of adopting a library.
