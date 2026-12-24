# Plan: Version from Conventional Commits

- **Spec:** [0003](../specs/0003-version-from-conventional-commits.md)
- **Branch:** `feat/version-from-conventional-commits`
- **Status:** In progress

## Tree

```
core ─┬─► A captured processes, Unix ──► C git history ─┐
      ├─► D commits, Bump, next Version ────────────────┤
      ├─► E Changelog text ─────────────────────────────┼─► H version command ─┐
      ├─► F version token in notch.toml ────────────────┤                      ├─► integration
      ├─► G reading and writing files ──────────────────┘                      │
      └─► B captured processes, Windows ───────────────────────────────────────┘
```

A, B, D, E, F and G run at the same time. C needs A because its tests run the
real `git`. H needs the real modules for the same reason.

## Core contract

- **Files:**
  - Headers, frozen: `src/notch/process.h`, `src/notch/process_support.h`,
    `src/notch/git.h`, `src/notch/versioning.h`, `src/notch/project.h`,
    `src/notch/files.h`, `src/notch/version_command.h`, `src/notch/cli.h`
  - Test helpers, frozen: `tests/test_support.h`, `tests/git_test_support.h`
  - Build, frozen: `CMakeLists.txt`, `tests/CMakeLists.txt`, listing every new
    source and test file below
  - Stubs, handed to the task that owns the file: `git.cc`, `versioning.cc`,
    `changelog.cc`, `project_version.cc`, `files.cc`, `version_command.cc`, and the
    new functions in `process_posix.cc`, `process_windows.cc` and
    `process_support.cc`. Each stub throws `std::logic_error("not implemented")`.
    New test files start with only their includes.
- **Verify:** `make build && make test && make lint`: all stubs link and every existing test passes.
- [x] Done

Every declaration gets a header comment, as `CODING_STANDARDS.md` asks. All
are in `namespace notch`.

```cpp
// process.h (additions; StepStartError's comment also names runCaptured)
struct CapturedResult {
    int exit_code;  // 128 + signal when a signal ended the program (Unix)
    std::string out;
    std::string err;
};
std::optional<std::filesystem::path> findOnPath(std::string_view name);
CapturedResult runCaptured(const std::filesystem::path &program, std::span<const std::string> args,
                           const std::filesystem::path &cwd);  // throws StepStartError

// process_support.h (addition)
// "<program>" then each argument quoted by the CommandLineToArgvW rules.
std::string windowsCommandLine(const std::filesystem::path &program, std::span<const std::string> args);

// git.h
struct Commit {
    std::string hash;     // 40 characters
    std::string message;  // full message
};
class GitError : public std::runtime_error {  // what(): step 3's message, without "notch: "
public:
    using std::runtime_error::runtime_error;
};
// All throw GitError. git is what findGit returned.
std::filesystem::path findGit();
void requireWorkTree(const std::filesystem::path &git, const std::filesystem::path &root);
void requireCommits(const std::filesystem::path &git, const std::filesystem::path &root);
bool tagNamesCommit(const std::filesystem::path &git, const std::filesystem::path &root, std::string_view tag);
// since is a tag name, without refs/tags/.
std::vector<Commit> commitsSince(const std::filesystem::path &git, const std::filesystem::path &root,
                                 const std::optional<std::string> &since);

// versioning.h (includes git.h for Commit); pure
enum class Bump { kNone, kPatch, kMinor, kMajor };
struct ConventionalCommit {
    std::string hash;
    std::string type;   // lowercase
    std::string scope;  // empty when absent
    std::string subject;
    bool breaking;
    std::string breaking_note;  // empty when absent
};
std::optional<ConventionalCommit> parseConventionalCommit(const Commit &commit);
Bump bumpFor(const ConventionalCommit &commit);
std::string nextVersion(std::string_view version, Bump bump);  // std::invalid_argument for kNone
std::string versionTag(std::string_view version);
std::string changelogSection(std::string_view version, std::string_view date,
                             std::span<const ConventionalCommit> commits);
std::string insertChangelogSection(const std::optional<std::string> &existing, std::string_view section);

// project.h (addition)
std::string withVersion(std::string_view project_file_text, std::string_view new_version);  // throws ProjectError

// files.h; both throw std::system_error, whose code().message() is the reason
std::string readFile(const std::filesystem::path &file);  // errc::no_such_file_or_directory when missing
void writeFileAtomically(const std::filesystem::path &file, std::string_view content);

// version_command.h
constexpr std::string_view kChangelogFileName = "CHANGELOG.md";
// The file-writing seam: writeFileAtomically, or a fake that throws std::system_error.
using FileWriter = std::function<void(const std::filesystem::path &file, std::string_view content)>;
std::string localDate();  // today as YYYY-MM-DD
// Steps 3 to 8 of the spec for a loaded Project. Returns the exit code.
int runVersion(const Project &project, bool dry_run, std::string_view date, const FileWriter &write_file,
               std::ostream &out, std::ostream &err);

// cli.h (additions)
constexpr int kExitNothingToRelease = 4;
constexpr int kExitGit = 5;
constexpr int kExitWrite = 6;

// tests/test_support.h (addition): sets a variable, or unsets it for
// std::nullopt, and restores it on destruction. setenv/unsetenv on Unix,
// _putenv_s on Windows. The name avoids the ScopedVariable in process_windows_test.cc.
class ScopedEnvironmentVariable {
public:
    ScopedEnvironmentVariable(std::string name, const std::optional<std::string> &value);
};

// tests/git_test_support.h: a throwaway repository driven through findOnPath
// and runCaptured. While it lives, GIT_CONFIG_GLOBAL is an empty file,
// GIT_CONFIG_NOSYSTEM is 1, and GIT_DIR, GIT_WORK_TREE and GIT_INDEX_FILE are unset.
class TestRepository {
public:
    TestRepository();  // git init -b main, with a user name and email; no commits
    const TempDir &dir() const;
    std::string git(const std::vector<std::string> &args) const;  // stdout; throws std::runtime_error on failure
    // Changes file, commits it with message kept verbatim (--cleanup=verbatim), returns the hash.
    std::string commit(const std::string &message, const std::filesystem::path &file = "file.txt") const;
    void tag(const std::string &name) const;
};
```

## Tasks

Test-first, per the `tdd` skill. `ctest` below means
`ctest --test-dir build/debug --output-on-failure`. Every task also passes `make lint`.

### A. Programs run with captured output on Unix

- **Needs:** core
- **Owns:** `src/notch/process_posix.cc`, `tests/process_test.cc`
- **Brief:** Implement `findOnPath` and `runCaptured`. `findOnPath` returns the
  first regular file on the `PATH` that notch may execute, made absolute. It
  skips empty entries and returns none when `PATH` is unset. `runCaptured` reuses
  the existing fork, exec and error-pipe code. The child's stdin is `/dev/null`,
  and stdout and stderr each go to a pipe. Read both with `poll` until both
  close, so a program that fills one pipe can't deadlock. Test it with more than 1 MiB
  on each stream. Every parent-side descriptor is close-on-exec. Handle `pipe`
  returning descriptors 0 to 2. Pass the environment through unchanged and do not
  install `IgnoreInterrupts`. A bad `cwd` or program throws `StepStartError`.
  Test arguments with spaces, quotes, newlines and the empty string, NUL bytes in the output,
  a non-zero exit, a signal death (`128 + n`), and stdin at end of file.
  `runStep` must behave as before.
- **Verify:** `make build && ctest -R Process`
- [x] Done

### B. Programs run with captured output on Windows

- **Needs:** core
- **Owns:** `src/notch/process_windows.cc`, `src/notch/process_support.cc`,
  `tests/process_windows_test.cc`, `tests/process_support_test.cc`
- **Brief:** Implement the new `windowsCommandLine` overload with the existing
  `quoteArgument`, and test it in `process_support_test.cc`, which runs on every platform:
  empty argument, spaces, quotes, trailing backslashes, newlines. Implement
  `findOnPath` (`<name>.exe` only) by moving the `PATH` walk out of `findShell`,
  which then calls it for `sh`. Implement `runCaptured` with `CreateProcessW`:
  stdin is `NUL`, stdout and stderr are pipes, and only the child's ends are
  inheritable. Close those ends in notch after the start, and read stderr on a
  second thread so neither pipe can block. The same cases as task A apply,
  using `cmd.exe` or `git.exe` as the program. No signal deaths on Windows.
- **Verify:** `make build && ctest -R ProcessSupport` locally. The Windows code
  compiles and runs only in the `windows-latest` CI job, so it stays unproven until integration.
- [x] Done

### C. Git history as typed functions

- **Needs:** core, A
- **Owns:** `src/notch/git.cc`, `tests/git_test.cc`
- **Brief:** Implement `git.h` with `runCaptured`, always with the Project root
  as `cwd`. Messages are in step 3 of the spec. Turn `StepStartError` into `GitError`.
  - `requireWorkTree`: `git rev-parse --is-inside-work-tree`. Output `false`
    (a bare repository, or inside `.git`) is "not in a git repository". So is a
    failure, unless the root or a parent holds `.git`: then it is
    `git rev-parse failed: <first stderr line>`.
  - `requireCommits`: `git rev-parse --verify --quiet HEAD^{commit}`. Exit 1
    means no commits; any other failure is `git rev-parse failed`.
  - `tagNamesCommit`: the same with `refs/tags/<tag>^{commit}`. Exit 1 is false
    (checked: also for a tag on a tree, which writes to stderr). Annotated tags count.
  - `commitsSince`: `git log -z --full-history --no-follow --no-show-signature --encoding=UTF-8
    --format=%H%x00%B [refs/tags/<since>..]HEAD -- .`. The output is
    `hash NUL message NUL`, repeated; empty output is no commits.

  Test against `TestRepository`: newest first, multi-line and non-ASCII messages,
  a branch with the tag's name, a Project root in a subfolder where only
  other folders changed, a merged branch whose change the other side already had, a squash merge
  (only the squash commit is listed), a worktree, `log.follow` and `log.showSignature` set in
  the repository's config, no `git` on the `PATH`, a corrupt `.git`.
- **Verify:** `make build && ctest -R '^Git'`
- [x] Done

### D. Commits parsed, and the next Version worked out

- **Needs:** core
- **Owns:** `src/notch/versioning.cc`, `tests/versioning_test.cc`
- **Brief:** Implement `parseConventionalCommit`, `bumpFor`, `nextVersion` and
  `versionTag` from the spec's "Conventional Commit parsing" and "Bump and next
  Version". Parse by hand, not with `std::regex`, and use ASCII-only character
  checks. A breaking note stops at the next blank line or footer line, as the spec defines them;
  test `Co-Authored-By: x`, `Refs #1` and a second `BREAKING CHANGE: ` directly below one.
  Increment numbers as decimal strings. Split off build metadata at the first `+` before
  looking for `-`: `1.0.0+build-5` is not a prerelease. Cover every row of the
  Bump table, all the graduation cases, carries (`9` → `10`, `99` → `100`) and
  every string in the spec's "Parsing" criteria.
- **Verify:** `make build && ctest -R '^Versioning'`
- [x] Done

### E. Changelog text

- **Needs:** core
- **Owns:** `src/notch/changelog.cc`, `tests/changelog_test.cc`
- **Brief:** Implement `changelogSection` and `insertChangelogSection` from the
  spec's "Changelog section". Build `ConventionalCommit` values by hand in the
  tests; don't use the parser. The section ends in a blank line. Insertion cases: no file, a
  `## ` line first in the file, `### ` lines (not a match), no `## ` line with zero, one
  and two trailing newlines, an empty file, and CRLF content, whose bytes stay as they are.
- **Verify:** `make build && ctest -R '^Changelog'`
- [x] Done

### F. The version token replaced in notch.toml text

- **Needs:** core
- **Owns:** `src/notch/project_version.cc`, `tests/project_version_test.cc`
- **Brief:** Implement `withVersion` with toml++ (ADR 0001), kept out of the
  header. Replace from the node's `source().begin` up to `source().end`, which is
  exclusive. Checked against the pinned toml++: both are exact for basic, literal, multi-line and
  escaped strings, and may be on different lines. Lines end at `\n`. Columns
  count **code points**, not bytes, and leave out a leading UTF-8 BOM, so convert them
  to byte offsets. Test the spec's literal-string case, CRLF, a BOM, a
  dotted key, a quoted key, an inline table with `"é😀"` before the version, `"""` strings
  over two lines, no final newline, and a Target whose text also holds the
  version. Text that doesn't parse, or has no `project.version` string, throws `ProjectError`.
- **Verify:** `make build && ctest -R '^ProjectVersion'`
- [x] Done

### G. Files read whole and written atomically

- **Needs:** core
- **Owns:** `src/notch/files.cc`, `tests/files_test.cc`, `src/notch/project_loader.cc`
- **Brief:** Move the loader's private `readFile` to `files.cc`, throwing
  `std::system_error`, and have the loader turn that into its `cannotRead`
  error. Its messages must not change. `writeFileAtomically` follows
  symlinks, writes a uniquely named temporary file next to the real file, copies an
  existing file's permissions onto it, checks the stream after closing, and
  renames it over the original. On any failure it removes the temporary file and leaves the
  original as it was. Test: create, replace, exact bytes (no newline translation),
  a directory as the destination, a missing folder, a symlink and permissions (Unix), and
  no temporary file left over after success or failure.
- **Verify:** `make build && ctest -R '^(Files|ProjectLoader|ProjectCommand)'`
- [x] Done

### H. The version command, from Project to written files

- **Needs:** C, D, E, F, G
- **Owns:** `src/notch/version_command.cc`, `tests/version_command_test.cc`
- **Brief:** Implement `runVersion` as steps 3 to 8 of the spec, in that order.
  Print a `GitError` as `notch: <what()>` and return `kExitGit`. Print the
  skipping lines only with `dry_run`, before the nothing-to-release check. Print
  `<old> -> <new>` before any write. Read both files and build both new texts before
  the first write; a missing `CHANGELOG.md` is `std::nullopt`, not an error. A
  `ProjectError` from `withVersion` prints its diagnostics and returns
  `kExitProject`. `localDate` uses `localtime_s` on Windows and `localtime_r`
  elsewhere; libc++ on macOS lacks `std::chrono::current_zone`.
  Tests call `runVersion` with a fixed date, a `TestRepository`, and
  `writeFileAtomically` or a fake writer. They cover the write failures, including the fake
  that fails only on `notch.toml`, the byte-identical criteria, and the order of output.
- **Verify:** `make build && ctest -R '^VersionCommand'`
- [x] Done

## Integration

- **Wires:**
  - `src/notch/cli.cc`: the usage line, argument checks (step 1), then
    `loadProjectFor` and `runVersion` with `localDate()` and `writeFileAtomically`.
    Arguments are checked before the Project is loaded.
  - `tests/cli_test.cc`: help and argument errors.
  - `tests/version_end_to_end_test.cc` (its file and CMake entry come with the
    core): the real command line through `run`, against `TestRepository`.
  - `docs/specs/0003-*.md` and `docs/specs/README.md`: tick the criteria, status `Implemented`.
- **Verify:** `make build && make test && make lint`, then per group of criteria:

  | Criteria              | Command                                               |
  |-----------------------|-------------------------------------------------------|
  | Command line          | `ctest -R '^(Cli\|VersionEndToEnd)'`                  |
  | Repository            | `ctest -R '^(Git\|VersionEndToEnd)'`                  |
  | Commits and Bump      | `ctest -R '^(Versioning\|VersionEndToEnd)'`           |
  | Nothing to release    | `ctest -R '^(VersionCommand\|VersionEndToEnd)'`       |
  | Parsing, Dry run      | `ctest -R '^(Versioning\|VersionCommand)'`            |
  | Changelog             | `ctest -R '^(Changelog\|VersionCommand)'`             |
  | Rewriting `notch.toml` | `ctest -R '^(ProjectVersion\|VersionEndToEnd)'`      |
  | Write failures        | `ctest -R '^(Files\|VersionCommand)'`                 |

  By hand: the spec's example in a scratch repository, with `--dry-run` first.
  On Windows and macOS: the `build-test` CI jobs pass. That needs a push, which the user approves.
- [x] Done

## Deviations

- **B:** most `runCaptured` tests on Windows start the test executable itself instead of
  `cmd.exe` or `git.exe`, because `cmd.exe` has its own quoting rules and can't echo
  arguments exactly. One test still runs the real `git`.
- **Integration:** the spec doesn't cover a local time that can't be read. `notch version` then
  prints `notch: cannot read the local time` and exits 6.
- **Integration:** the spec's example shows 13 added Changelog lines; notch adds 14, as the
  contract says. The example needs correcting.
