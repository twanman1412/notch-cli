# Plan: Release with `notch version --release`

- **Spec:** [0004](../specs/0004-release-with-notch-version.md)
- **Branch:** `feat/version-release`
- **Status:** In progress

## Tree

```
core ─┬─► A (git functions) ─► D (release flow) ─┐
      ├─► B (command line) ──────────────────────┼─► integration
      └─► C (end-to-end tests) ──────────────────┘
```

D needs A because `runVersion` calls the git functions directly and its tests
use real repositories. A fake git would be a seam only the tests need.

## Core contract

- **Files:** `src/notch/git.h`, `src/notch/version_command.h`,
  `src/notch/versioning.h`, `src/notch/versioning.cc`, `src/notch/files.h`,
  `src/notch/files.cc`, `src/notch/cli.h`, `tests/git_test_support.h`,
  `tests/versioning_test.cc`, `tests/files_test.cc`, `tests/CMakeLists.txt`,
  `tests/release_end_to_end_test.cc` (an empty suite, so CMake is frozen).
  Also the stubs in `src/notch/git.cc`, and the changed call of `runVersion` in
  `src/notch/version_command.cc`, `src/notch/cli.cc` and
  `tests/version_command_test.cc`. Those files then belong to A, D, B and D.
- **Verify:** `make build && make test && make lint`. Every existing test passes,
  and so do the new tests for `releaseCommitMessage` and `writeTarget`.
- [x] Done

Every declaration gets its full header comment here, since the tasks build
against those comments.

`src/notch/git.h`. "None of them changes the repository" in the comment above
the functions now holds for all but the last three.

```cpp
class GitError : public std::runtime_error {
public:
    explicit GitError(const std::string &message, std::string output = {});

    // Everything git wrote to stderr, for commitFiles and createTag when git
    // ran and failed; empty otherwise.
    const std::string &output() const;
};

bool isShallowClone(const std::filesystem::path &git, const std::filesystem::path &root);

// Whether HEAD is on a branch, not detached.
bool headIsOnBranch(const std::filesystem::path &git, const std::filesystem::path &root);

// Whether a tracked file anywhere in the repository, also outside root, has
// staged or unstaged changes. Untracked files don't count.
bool hasUncommittedChanges(const std::filesystem::path &git, const std::filesystem::path &root);

// Whether refs/tags/<tag> exists, whatever it points at.
bool tagExists(const std::filesystem::path &git, const std::filesystem::path &root, std::string_view tag);

// Stages files, then commits exactly those with message, following the user's
// hooks and signing. files are paths as writeTarget returns them. Returns the
// new commit's full hash. Throws GitError "git add failed: exit code <n>" or
// "git commit failed: exit code <n>", with output(); files may be staged then.
std::string commitFiles(const std::filesystem::path &git, const std::filesystem::path &root,
                        std::span<const std::filesystem::path> files, std::string_view message);

// Puts file's index entry back to HEAD, removing it when HEAD has none. The
// work tree is left alone. Does nothing for a file outside the work tree.
void restoreIndexEntry(const std::filesystem::path &git, const std::filesystem::path &root,
                       const std::filesystem::path &file);

// Creates the annotated tag on commit, a full hash. Throws GitError
// "git tag failed: exit code <n>", with output().
void createTag(const std::filesystem::path &git, const std::filesystem::path &root, std::string_view tag,
               std::string_view message, std::string_view commit);
```

The stubs throw `GitError("<function> is not implemented")`.

`src/notch/version_command.h`. The comment on `runVersion` takes over the order
of steps, output and restore rules of the spec.

```cpp
struct VersionOptions {
    bool dry_run = false;  // print what would happen and change nothing
    bool release = false;  // also commit and tag
};

int runVersion(const Project &project, const VersionOptions &options, std::string_view date,
               const FileWriter &write_file, std::ostream &out, std::ostream &err);
```

The stub honours `dry_run` and ignores `release`.

`src/notch/versioning.h`, implemented in the core:

```cpp
// The release commit's message for version: "chore(release): v" + version.
std::string releaseCommitMessage(std::string_view version);
```

`src/notch/files.h`, implemented in the core on top of `followSymlinks`:

```cpp
// The file that writeFileAtomically(file, ...) replaces or creates: file with
// every symlink followed, also those in its folders, as an absolute path. It
// may not exist. Throws std::system_error when a link or folder can't be read.
std::filesystem::path writeTarget(const std::filesystem::path &file);
```

git refuses a path that goes through a symlinked folder, so the folder has to be
made canonical too. Test a plain file, a link, a dangling link, a link through a
linked folder, and a missing folder.

`src/notch/cli.h`: `constexpr int kExitReleaseRefused = 7;`, and updated comments
on `kExitGit` and `run`.

`tests/git_test_support.h`, new members of `TestRepository`:

```cpp
// Installs an executable hook, such as "pre-commit". script is what follows "#!/bin/sh\n".
void addHook(const std::string &name, std::string_view script) const;

// Clones HEAD's branch with --depth 1 through a file:// URL into folder, which
// must be empty or missing, and sets the same user name and email there.
void shallowCloneTo(const std::filesystem::path &folder) const;

// What HEAD is on, its commit, every ref with its object, and the index
// entries, as text. Equal before and after means that none of them changed.
std::string state() const;
```

## Tasks

### A. The git functions work on real repositories

- **Needs:** core
- **Owns:** `src/notch/git.cc`, `tests/git_test.cc`
- **Brief:** Replace the seven stubs. Keep `runGit` as the only way to start git,
  and keep the subcommand, not a global option, in `git <subcommand> failed`.
  These commands were tried with git 2.56 and behave as described:
  - `isShallowClone`: `rev-parse --is-shallow-repository` prints `true`.
  - `headIsOnBranch`: `symbolic-ref --quiet HEAD` exits 0, or 1 when detached.
  - `hasUncommittedChanges`: `--no-optional-locks status --porcelain -z
    --untracked-files=no` prints anything. Submodules get no option and no test:
    the spec leaves them to git.
  - `tagExists`: `show-ref --verify --quiet refs/tags/<tag>` exits 0, or 1 when
    missing. Any other exit code of these four is a `GitError` with git's first
    stderr line, as the existing functions do.
  - `commitFiles`: `--literal-pathspecs add -- <files>`, then
    `--literal-pathspecs commit --quiet -m <message> -- <files>`, then
    `rev-parse HEAD`. No `--no-verify` and no signing options. `add` can stage
    one file and still fail on the other, so it is not all or nothing.
  - `restoreIndexEntry`: `--literal-pathspecs reset --quiet -- <file>`. It exits 0
    for a file git doesn't know, but fails for a file outside the work tree.
    Compare with `rev-parse --show-toplevel`, made canonical, first.
  - `createTag`: `tag -a <tag> -m <message> <commit>`.

  Paths go to git as UTF-8 with forward slashes (`generic_u8string`), because
  `runCaptured` takes UTF-8 arguments on Windows. For `add`, `commit` and `tag`,
  `what()` always names the exit code and `output()` holds the whole stderr,
  byte for byte. When git can't be started, `what()` holds the reason.

  Test at least: a subfolder as root; staged, unstaged and deleted files, and a
  change outside root; only untracked files; a tag on a commit, on a tree and missing, and a branch
  with the tag's name; committing tracked, untracked and ignored files, and a
  file called `[x]*`; that another untracked file stays out of the commit; a
  `pre-commit` hook that writes two lines and fails; restoring a tracked, a new
  and an outside file; and a tag that fails because `tag.gpgSign` is on and
  `gpg.program` names a missing file.
- **Verify:** `make build && ctest --test-dir build/debug -R '^GitTest' --output-on-failure && make lint`
- [x] Done

### B. The command line accepts `--release`

- **Needs:** core
- **Owns:** `src/notch/cli.cc`, `tests/cli_test.cc`
- **Brief:** Parse `--dry-run` and `--release` in any order, each at most once,
  into `VersionOptions`. Anything else, a repeat included, prints
  `notch: version takes only --dry-run and --release, got '<arg>'`, then usage,
  and exits 2, before the Project is loaded. Replace the `version` lines of
  `kUsage` with the three lines in the spec's Contract, exactly. Update the
  existing tests for the new message and usage, and add tests for
  `--release --release`, `--release extra` and `--release=yes`. The tests must
  not depend on what `runVersion` does with `release`.
- **Verify:** `make build && ctest --test-dir build/debug -R '^CliTest' --output-on-failure && make lint`
- [x] Done

### C. End-to-end tests cover the acceptance criteria

- **Needs:** core
- **Owns:** `tests/release_end_to_end_test.cc`
- **Brief:** Write the suite `ReleaseEndToEndTest`, in the style of
  `tests/version_end_to_end_test.cc`: through `run`, with real repositories and
  files, one or more tests for each acceptance criterion under Release, Release
  checks and Dry run. Add these from the other groups: both flag orders give the
  same output; plain `notch version` makes no commit or tag, and works detached
  and with uncommitted changes; and under Failures the hook, no `CHANGELOG.md`
  beforehand, rerun after the hook is removed, and failing tag criteria. The two
  Failures criteria about the file-writing seam belong to D.

  Take every expected output from the spec, not from the code. Compare `state()`
  and both files before and after each refusal, dry run and failed commit. For
  the failing tag, set `tag.gpgSign` and point `gpg.program` at a missing file,
  then turn signing off and run the printed `git tag` command. Also cover an
  ignored `CHANGELOG.md`, and a `CHANGELOG.md` that links to a file outside the
  repository: both exit 5, restore everything and print no `cannot restore`
  line. Leave symlink tests out on Windows, as `tests/files_test.cc` does.

  Until D and B are merged, most of these tests fail. Report which ones do, and
  check that each fails because of the missing feature and not in its setup.
- **Verify:** `make build && make lint`, and
  `ctest --test-dir build/debug -R '^ReleaseEndToEndTest'` runs every test
  without a crash or a setup error
- [x] Done

### D. `runVersion` releases, and restores on failure

- **Needs:** A
- **Owns:** `src/notch/version_command.cc`, `tests/version_command_test.cc`
- **Brief:** Add `options.release` to `runVersion`, in the spec's Order of steps.
  Without it, output and behaviour stay exactly as they are, including the
  `was already written` line.
  - Checks run after `requireCommits` and before the commits are read, also with
    `dry_run`: shallow, detached, uncommitted changes. The tag check comes after
    the Bump and before `<old> -> <new>`. Refusals exit `kExitReleaseRefused`;
    a `GitError` from a check exits `kExitGit`.
  - Both files' original contents are kept in memory before the first write, with
    "didn't exist" kept apart from "empty". Work out both `writeTarget` paths
    before the first write too, and give those to `commitFiles`. Messages keep
    using the paths as they are now, `project.file` and the Changelog's own path.
  - A failed write restores only the files already written, without touching the
    index. A failed commit restores both contents and both index entries. Contents
    go back through `write_file`; a Changelog that didn't exist is removed at its
    `writeTarget`, so a dangling link stays. Attempt everything, print
    `notch: cannot restore <path>: <reason>` for each failure, and keep the
    original exit code.
  - On a failed commit or tag, print `output()` unchanged, plus a newline when it
    doesn't end in one, then `notch: <what()>`. For a tag, the
    `is committed but not tagged` line follows, with the full hash. Never restore
    after the commit has succeeded.

  Test at least, with a fake `FileWriter` where a write has to fail: `notch.toml`
  fails after the Changelog was written, with and without a Changelog beforehand;
  the commit fails and restoring one file fails, while the other is still
  restored; `CHANGELOG.md` as a dangling link with a failing hook; the order of
  output lines with `out` and `err` as one stream; and each refusal with
  `dry_run`, where nothing goes to `out`.
- **Verify:** `make build && ctest --test-dir build/debug -R '^VersionCommand' --output-on-failure && make lint`
- [x] Done

## Integration

- **Wires:** nothing new at runtime: `cli.cc` already passes `VersionOptions` to
  `runVersion`. Update the `In code` line of Release in `GLOSSARY.md` to
  `VersionOptions::release`, `runVersion` in `src/notch/version_command.h`.
- **Verify:** `make build && make test && make lint`, with nothing skipped on
  Linux. Then per group of acceptance criteria:

  | Criteria | Command |
  |---|---|
  | Command line | `ctest --test-dir build/debug -R '^(CliTest\|ReleaseEndToEndTest)'` |
  | Release, Release checks, Dry run | `ctest --test-dir build/debug -R '^ReleaseEndToEndTest'` |
  | Failures | `ctest --test-dir build/debug -R '^(ReleaseEndToEndTest\|VersionCommandTest)'` |

  Also run the binary by hand in a scratch repository: the spec's first example,
  up to `git push --follow-tags` to a local bare repository, and its refusal
  example. macOS and Windows are checked by the CI jobs of the pull request.
- [x] Done

## Deviations

- **Known limitation, accepted with the core:** `commitFiles` runs `rev-parse HEAD`
  after the commit. If only that step fails, it throws although the commit
  exists, and `runVersion` restores the files as if the commit had failed. The
  contract stays as planned, because this is very unlikely.
- **A, literal paths:** `commitFiles` and `restoreIndexEntry` put `:(literal)` in
  front of each path instead of passing `--literal-pathspecs`. git hands that
  option on to hooks, where a `pre-commit` hook with a pattern such as `'*.cc'`
  then matches nothing. The test `AHookCanStillUsePatterns` covers it.
- **D, plain `notch version`:** it now also calls `writeTarget` before its first
  write. Only when a link or folder can't be read at that moment does it report
  `cannot write` one step earlier than before.
