# 0003. Read git history through the git CLI

- **Status:** Accepted
- **Date:** 2026-12-24

## Context

`notch version` works out the next Version from the Conventional Commits since
the last Version tag ([spec 0003](../specs/0003-version-from-conventional-commits.md)).
To do that, notch has to find the repository, check whether a tag exists, and
list the commits in a range that change files under the Project root, with their
hashes and full messages. This has to work on Linux, macOS and Windows, in plain
clones as well as worktrees, submodules, shallow clones and sparse checkouts. Every
later git feature (the Release spec: committing, tagging) will build on the same
access, so changing it later means reworking all of them and their tests.

## Decision

We run the `git` program found on the `PATH`, in the Project root, with
arguments notch chooses and its stdout and stderr captured. Output is asked for
in a machine-readable form (`-z` and NUL- or unit-separator-delimited `--format`
fields), never parsed from human-readable output. A small `git` module hides
the commands behind typed functions. Starting a process and capturing its
output becomes a new function in notch's own process layer
([ADR 0002](0002-start-step-processes-with-own-platform-layer.md)).

## Alternatives

- **libgit2** (linked through FetchContent like toml++): no runtime dependency
  on git and no output parsing. It lost because it is a large C library to
  build and test on every platform, and it lags git on worktrees, sparse
  checkouts, partial clones and config such as `safe.directory`, so notch
  would sometimes see the repository differently from the user's own git.
- **Reading `.git` directly**: no dependency at all, but packfiles, packed refs
  and worktree layouts make it a git reimplementation.

## Consequences

- No new build dependency. notch needs `git` on the `PATH` for `notch version`.
  Anyone versioning from git history has it, and notch reports its absence
  with its own exit code.
- notch sees exactly what the user's git sees, including their config.
- The process layer gains captured output, which ADR 0002 expected. Windows
  argument quoting for `git.exe` is ours to get right and to test.
- Tests need a real `git` to build throwaway repositories, which CI already has.
