# Architecture

Verified against 9245d0e on 2026-12-24.

notch is a single C++20 executable. It finds and validates a `notch.toml`, then
prints the Project, runs its Targets through the Shell, or works out the next
Version from git history. Everything lives in one static library, `notch_core`;
[`src/main.cc`](src/main.cc) only calls `notch::run()`, so tests can drive the whole
CLI in-process. The two outside worlds, processes and git, each sit behind one
header. Terms are defined in [`GLOSSARY.md`](GLOSSARY.md).

## Commands

| Task             | Command                                                       |
|------------------|---------------------------------------------------------------|
| Set up a clone   | `make dev-setup`                                              |
| Build            | `notch run build`                                             |
| Test             | `notch run test`                                              |
| Test in parallel | `./build/debug/notch run test -- -j 8`                        |
| Some tests       | `./build/debug/notch run test -- -R <regex>`                  |
| Lint / format    | `notch run lint` / `notch run format`                         |
| Run your build   | `./build/debug/notch run dev -- <arg>...`                     |
| Package          | `notch run package`                                           |
| Clean            | `notch run clean`                                             |
| Without notch    | `cmake -S . -B build/plain && cmake --build build/plain`      |

All were run on Linux; the Windows and macOS builds are _unverified_ here and
covered by CI. Passing arguments after `--` needs a notch newer than 0.0.1, hence
`./build/debug/notch`.

## Layout

`src/notch/`, from the command line down. A header's functions may be implemented
in several `.cc` files.

- [`cli.h`](src/notch/cli.h) / `cli.cc`: parses the command line, dispatches the
  Subcommands and defines every exit code. Depends on all the modules below.
- [`project.h`](src/notch/project.h): the `Project`, `Target` and `Diagnostic` types and
  `ProjectError`. Implemented by `project.cc` (errors), `discovery.cc`
  (`findProjectFile`), `project_loader.cc` (`loadProject`: parse and validate) and
  `project_version.cc` (`withVersion`: replaces only the Version's bytes). The last two
  are the only users of toml++.
- [`project_rules.h`](src/notch/project_rules.h), [`dependency_graph.h`](src/notch/dependency_graph.h):
  value rules (names, SemVer, `cwd`) and cycle detection, used by the loader.
- [`project_printer.h`](src/notch/project_printer.h): the `notch project` report.
- [`runner.h`](src/notch/runner.h): `runOrder` (`run_order.cc`) and `runTargets`
  (`runner.cc`). Depends on `project`, `process` and `target_arguments`.
- [`target_arguments.h`](src/notch/target_arguments.h): quotes Target arguments for `sh`
  or `cmd.exe` and appends them to a Step.
- [`version_command.h`](src/notch/version_command.h): orchestrates `notch version`, with
  rollback for `--release`. Depends on `versioning`, `git`, `files` and `project`.
- [`versioning.h`](src/notch/versioning.h): pure functions, no I/O or clock. Commit parsing
  and Version arithmetic are in `versioning.cc`, Changelog text in `changelog.cc`.
- [`git.h`](src/notch/git.h): every git call, made by running the `git` program (ADR 0003).
- [`process.h`](src/notch/process.h): starts processes (ADR 0002). `runStep` goes through the
  Shell with inherited stdio; `runCaptured` runs a program directly and captures its output.
  CMake picks `process_posix.cc` or `process_windows.cc`; `process_support.cc` holds the
  platform-neutral parts, so they are tested everywhere.
- [`files.h`](src/notch/files.h): whole-file reads and atomic, symlink-following writes.
- `version.h.in`: becomes `build/<dir>/generated/notch/version.h`.

Elsewhere:

- [`tests/`](tests/): mostly one `<module>_test.cc` per module, plus `*_command_test.cc` and
  `cli_test.cc` for the CLI, and `*_end_to_end_test.cc`, which run the built binary.
  `test_support.h` has temporary folders and scoped environment;
  `git_test_support.h` has throwaway repositories isolated from your git configuration.
- [`scripts/`](scripts/): `install-notch.sh` (install a release), `package.sh` (build an
  archive), `platform.sh` (shared platform detection).
- [`.github/workflows/`](.github/workflows/): `ci.yml`, `release-pr.yml` (develop to
  `release/next`), `release.yml` (tag, archives, publish, merge back).
- [`.githooks/`](.githooks/): commit message and formatting checks, enabled by `make dev-setup`.
- [`docs/`](docs/): specs and ADRs. The specs hold the exact messages and edge cases.
- `build/`, `dist/`: generated and ignored by git.

## Flow: `notch run test -- -R Foo`

1. [`src/main.cc`](src/main.cc): passes the arguments and streams to `run()`.
2. [`src/notch/cli.cc`](src/notch/cli.cc): reads global options, then `runRun` splits at the first `--`.
3. [`src/notch/discovery.cc`](src/notch/discovery.cc): finds `notch.toml`, unless `--file` names it.
4. [`src/notch/project_loader.cc`](src/notch/project_loader.cc): parses and validates it, using
   `files`, `project_rules` and `dependency_graph`. It collects every problem before throwing.
5. [`src/notch/cli.cc`](src/notch/cli.cc): checks the Target names, finds the Shell and checks
   that it can pass the arguments.
6. [`src/notch/run_order.cc`](src/notch/run_order.cc): puts Dependencies first (`build`, `test`).
7. [`src/notch/runner.cc`](src/notch/runner.cc): echoes each Step to stderr and runs it, stopping at
   the first failure. [`target_arguments.cc`](src/notch/target_arguments.cc) adds the arguments to
   the named Target's last Step only.
8. [`src/notch/process_posix.cc`](src/notch/process_posix.cc) or `process_windows.cc`: starts the
   Shell in the Target's `cwd` with its `env`, and waits.

`notch version` shares steps 1 to 4, then goes through `version_command.cc` to `git.cc`,
`versioning.cc`, `changelog.cc`, `project_version.cc` and `files.cc`.

## Conventions

- Results go to `out`, diagnostics and Step echoes to `err`, as streams passed in. Nothing in
  the library uses `std::cout`.
- Modules throw typed errors (`ProjectError`, `GitError`, `StepStartError`); the
  command layer (`cli.cc`, `runner.cc`, `version_command.cc`) turns them into messages and exit codes.
- Header comments are full contracts: messages, order of checks, what is thrown. Change
  them with the code. Headers marked "Internal to notch_core" are helpers.
- User text and commands are UTF-8 internally; `process_windows.cc` converts at the boundary.
- Tests use real files, processes and git repositories. The one injected fake is `FileWriter`,
  to make writes fail.

## Hazards

- **Two notches.** `notch run` uses the released notch on your `PATH`, and so does CI.
  `notch.toml` can't use a new Project file feature until a release has it.
- **The Version line is read without a TOML parser** by `CMakeLists.txt`, `scripts/package.sh` and
  `release.yml`. It must stay `version = "<Version>"` at the start of a line, and no other line in
  `notch.toml` may look like that.
- **CI depends on CLI output.** `release-pr.yml` relies on exit code 4 and on the text after
  ` -> ` from `notch version`.
- **`notch version --release` is not how notch itself is released.** The workflows use plain
  `notch version` and tag after the merge; see [`AGENTS.md`](AGENTS.md).
- **New files need registering** in [`CMakeLists.txt`](CMakeLists.txt) or
  [`tests/CMakeLists.txt`](tests/CMakeLists.txt); an unlisted test file is silently not built.
- **Two process implementations.** A change to `process.h` needs both, and each platform
  compiles only its own, so only CI checks the other.
- **After `fork()`** in `process_posix.cc`, the child may make only async-signal-safe calls;
  build everything it needs before.
- **Exit codes live in `cli.h`**, so `runner.cc` and `version_command.cc` include the layer above them.
- **`clang-format off` around the first include** in `discovery.cc`, `project_loader.cc`,
  `project_version.cc` and `changelog.cc` is deliberate: their own header has another name
  (`project.h` or `versioning.h`), so the formatter would move it.
- **The formatter version matters**: lint expects the one in `.clang-format-version`. The
  pre-commit hook checks the files on disk, not the staged content.
- **The first configure of a build folder needs the network**, for toml++ and GoogleTest.
- **Churn** is highest in `cli.cc`, `cli.h` and the two `CMakeLists.txt` files: every feature touches them.
