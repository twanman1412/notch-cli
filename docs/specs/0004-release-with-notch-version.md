# 0004. Release with `notch version --release`

- **Status:** Implemented
- **Date:** 2026-12-24

## Problem

`notch version` (spec 0003) writes the next Version to `notch.toml` and its
section to `CHANGELOG.md`, then stops. The developer still has to commit those
two files and create the Version tag by hand. That tag is where the next
`notch version` starts counting. If it is forgotten, mistyped or put on the
wrong commit, the next run counts the wrong commits, which gives a wrong Bump
and repeats entries in the Changelog. Nothing warns about it.

## Behaviour

`notch version --release` does what `notch version` does, then commits the two
files and tags that commit. The result is a Release, ready to push:

```console
$ notch version --release
0.1.0 -> 0.2.0
committed 1a2b3c4 chore(release): v0.2.0
tagged v0.2.0
$ git push --follow-tags
```

It refuses to start when the Release would not be sound: in a shallow clone, on
a detached `HEAD`, with uncommitted changes to tracked files, or when the new
Version tag exists.
Nothing is written then:

```console
$ notch version --release
notch: cannot release: tracked files have uncommitted changes
$ echo $?
7
```

If the commit fails, for example because a hook rejects it, notch puts both
files back as they were. The developer fixes the cause and runs the same
command again.

`--release --dry-run` runs the same checks, then prints what would happen
without changing anything. Plain `notch version` behaves as before.

## Out of scope

- Pushing, and publishing on a git host (GitHub releases, binaries).
- Pull request flows, where the tag is created only after a merge. These keep
  using plain `notch version` and create the tag in CI. notch's own release
  workflow is one of them and doesn't change.
- Tagging the Version already in `notch.toml` without a Bump.
- Configuring the commit message, tag name or tag message, and any new
  `notch.toml` key.
- Running Targets, such as `test`, before a Release.
- Undoing a finished Release.

## Contract

### Command line

```
  version [--dry-run] [--release]
                      bump the Version from Conventional Commits;
                      --release also commits and tags it
```

`--dry-run` and `--release` can come in either order, each at most once.
Anything else prints
`notch: version takes only --dry-run and --release, got '<arg>'`, then usage,
and exits 2. This replaces the message in spec 0003.

Exit codes in `src/notch/cli.h`:

| Constant              | Value | Meaning                                                      |
|-----------------------|-------|--------------------------------------------------------------|
| `kExitGit`            | 5     | as in spec 0003; also when the commit or the tag fails       |
| `kExitWrite`          | 6     | as in spec 0003                                              |
| `kExitReleaseRefused` | 7     | new: a release check failed; nothing was written             |

### Order of steps

The steps of spec 0003, with the additions of `--release` in bold. notch stops
at the first failure.

1. Arguments, Project and repository, as in spec 0003.
2. **Release checks**, in this order. Each failure exits 7:
   - the repository is a shallow clone:
     `notch: cannot release: this is a shallow clone; fetch the full history and tags first`;
   - `HEAD` is detached: `notch: cannot release: HEAD is not on a branch`;
   - a tracked file anywhere in the repository has staged or unstaged changes:
     `notch: cannot release: tracked files have uncommitted changes`.
     Untracked files are allowed.
3. Commits, parsing and Bump, as in spec 0003. Nothing to release exits 4.
4. **Tag check.** If `refs/tags/v<new Version>` exists, whatever it points at:
   `notch: cannot release: tag v<new Version> already exists`, exit 7.
5. Print `<old> -> <new>`. With `--dry-run`, print the blank line and Changelog
   section of spec 0003, **then `would commit chore(release): v<new>` and
   `would tag v<new>`**, and exit 0.
6. Write `CHANGELOG.md`, then `notch.toml`, as in spec 0003. **If a write
   fails, restore (see below)** and exit 6.
7. **Commit** exactly those two files, with message
   `chore(release): v<new Version>`. On success, print
   `committed <hash7> chore(release): v<new>`. On failure, restore and exit 5.
8. **Tag** that commit with an annotated tag `v<new Version>`, whose message is
   `v<new Version>`. On success, print `tagged v<new>` and exit 0. On failure,
   keep the commit, print
   `notch: v<new> is committed but not tagged; finish with: git tag -a v<new> -m v<new> <full hash>`,
   and exit 5.

Results go to stdout, and every `notch:` line to stderr. When the commit or tag
fails, notch prints everything git wrote to stderr, hook output included, then
`notch: git <subcommand> failed: exit code <n>`.

### Restoring

`notch.toml` and `CHANGELOG.md` get back the exact bytes they had before step 6,
and their index entries are put back too. A `CHANGELOG.md` that notch created is
deleted. Every file is attempted, even when an earlier one fails. A file that
can't be restored prints `notch: cannot restore <path>: <reason>`. The exit code
stays that of the original failure.

With `--release`, a failed write no longer prints the `was already written` line
of spec 0003, because the file is restored.

### Modules

Names and meaning. The plan freezes exact signatures.

- `src/notch/git.h` gains functions that:
  - tell whether the repository is a shallow clone;
  - tell whether `HEAD` is on a branch;
  - tell whether any tracked file in the repository has uncommitted changes;
  - tell whether `refs/tags/<tag>` exists, whatever it points at
    (`tagNamesCommit` only accepts commits);
  - commit exactly the given files with a message, and return the full hash;
  - put the index entries of the given files back to `HEAD`;
  - create an annotated tag on a given commit.

  The last three are the first functions in this module that change the
  repository. They throw `GitError`, which carries git's full stderr for the
  commit and the tag.
- `src/notch/version_command.h`: `runVersion` learns whether to release, next
  to `dry_run`.
- `src/notch/versioning.h` gains `releaseCommitMessage(version)`, pure, which
  returns `"chore(release): v" + version`.
- `src/notch/cli.h` gains `kExitReleaseRefused`.

## Decisions

- **Commit and tag, but no push.** It works with any git host, needs no network
  or credentials, and can be undone locally until the developer pushes.
- **A flag on `notch version`, not a new Subcommand.** A Release is the same
  Bump taken further, and every step of spec 0003 is shared.
- **Direct flow only.** In a pull request flow the tag has to wait for the
  merge, which needs a second mode. CI can already do that with `git tag`.
- **Tracked changes are refused; untracked files are not.** The tag then matches
  the tracked files that were built and tested, and stray files don't block it.
  The whole repository is checked, not only the Project root, because a tag
  marks the whole repository.
- **Detached `HEAD` is refused**, so the Version always lands on a branch. CI has
  to check out a branch by name.
- **Restore when the commit fails.** Otherwise the rerun would be refused for
  uncommitted changes that notch itself made.
- **Keep the commit when the tag fails.** notch never moves a branch backwards,
  and one printed command finishes the Release.
- **Exit code 7 for refusals**, so CI can tell "fix your work tree" from "git
  broke".
- **Hooks and signing follow the user's git configuration.** notch passes no
  `--no-verify` and no signing options. The fixed message is a Conventional
  Commit, so hooks that check for one accept it.
- **Through the git CLI**, as in
  [ADR 0003](../adr/0003-read-git-history-through-the-git-cli.md), which foresaw
  committing and tagging.
- **`git commit -- <files>`, not low-level git commands.** Building the commit with
  `git commit-tree` would leave nothing to restore, but it skips the hooks.
- **Assumption:** an untracked `notch.toml` or `CHANGELOG.md` is allowed and
  becomes tracked by the release commit. An ignored one makes the commit fail,
  and is restored.
- **Assumption:** when either file is a symlink, notch commits the file it leads
  to, since that is the file written. If that file is outside the repository, the
  commit fails and it is restored.
- **Assumption:** an unfinished merge makes git refuse the commit. That is
  handled as a failed commit.
- **Known limitation: interrupts.** Ctrl-C between the first write and the
  commit leaves the files changed. `git restore` puts tracked files back.
- **Shallow clones are refused.** With part of the history missing, the next
  Version can be wrong, and here it would also be committed and tagged. Plain
  `notch version` keeps the limitation recorded in spec 0003.
- **Known limitation: missing tags.** A full clone fetched without its tags isn't
  detected: every commit counts, as in spec 0003.
- **Interpretation:** the commit step stages the two files with `git add`
  first, because `git commit -- <files>` refuses untracked ones. When staging
  fails, as for an ignored file, the commit has failed, and the message is
  `notch: git add failed: exit code <n>`.
- **Interpretation:** when `git add`, `git commit` or `git tag` can't be started,
  there is no exit code, and the reason comes after `failed: `, as in spec 0003.
  What git or a hook writes during a commit or tag that succeeds isn't shown.
- **Interpretation:** a release check that git itself can't answer is a git
  failure, not a refusal: it exits 5 with the message of spec 0003.
- **Interpretation:** "uncommitted changes" is what `git status` reports for
  tracked files. Files marked `assume-unchanged` or `skip-worktree` stay hidden,
  as they do there.
- **Known limitation: submodules are supported but not accounted for.**
  `--release` works in a repository that has them, but notch has no handling or
  tests for them. Whether a changed submodule blocks a Release is whatever
  `git status` says under the user's configuration.
- **Interpretation:** only what notch changed is restored. A file whose write
  failed is still as it was, so it isn't written again, and index entries are
  put back only once the commit step has started. A file outside the repository
  has no index entry to put back.
- **Interpretation:** when `CHANGELOG.md` is a symlink to a file that doesn't
  exist, notch creates that file. Restoring deletes it and keeps the link.
- **Interpretation:** when the tag fails, the `is committed but not tagged` line
  comes last, after git's stderr and `notch: git tag failed: exit code <n>`.
- **Interpretation:** a file whose content and index entry both can't be restored
  prints one `cannot restore` line for each.
- **Paths are marked `:(literal)`, not passed with `--literal-pathspecs`.** git
  hands that option on to hooks, where a `pre-commit` hook with a pattern such as
  `'*.cc'` would then match nothing and check nothing.
- **Known limitation: reading the new commit's hash.** notch asks git for the hash
  after the commit. If only that step fails, notch treats the commit as failed and
  restores both files, although the commit exists. This is very unlikely, so the
  contract doesn't tell the two failures apart.
- **Interpretation:** plain `notch version` also works out which files it will
  really write before its first write. If a link or folder can't be read at that
  moment, `cannot write` comes before anything is written.

## Acceptance criteria

Command line

- [x] `notch --help` lists `version [--dry-run] [--release]`.
- [x] `notch version extra`, `notch version --release --release` and
      `notch version --dry-run --dry-run` print the
      `version takes only --dry-run and --release` message and usage, and exit 2.
- [x] `--release --dry-run` and `--dry-run --release` give the same output.
- [x] Without `--release`, `notch version` creates no commit or tag, and works
      on a detached `HEAD` and with uncommitted changes, as before.

Release

- [x] At `0.1.0` with tag `v0.1.0` and then `feat: a`, `--release` prints the
      `0.1.0 -> 0.2.0`, `committed` and `tagged` lines, and exits 0.
- [x] `HEAD` is then one new commit on the same branch, with message
      `chore(release): v0.2.0`, that changes only `notch.toml` and
      `CHANGELOG.md`. The printed hash is its first 7 characters.
- [x] `v0.2.0` is an annotated tag on that commit, with message `v0.2.0`.
- [x] `git status` then shows no changes to tracked files.
- [x] Running `--release` again right away exits 4 with
      `no releasable commits since v0.2.0`. After a later `fix: b`, it releases
      `0.2.1`, whose Changelog section lists only `fix: b`.
- [x] With no Version tag and no `CHANGELOG.md`, the first Release works, and
      the commit adds `CHANGELOG.md`.
- [x] With `notch.toml` in `app/`, the commit holds `app/notch.toml` and
      `app/CHANGELOG.md`.
- [x] With `--file other.toml`, the commit holds `other.toml`.
- [x] With `CHANGELOG.md` a symlink to `docs/log.md`, the commit holds
      `docs/log.md`, and the link stays.

Release checks

- [x] In a clone made with `--depth 1`, it prints
      `cannot release: this is a shallow clone; fetch the full history and tags first`
      and exits 7. After `git fetch --unshallow --tags`, it releases. Plain
      `notch version` still works in the shallow clone.
- [x] On a detached `HEAD`, it prints `cannot release: HEAD is not on a branch`
      and exits 7.
- [x] With an unstaged change, a staged change or a deleted tracked file, it
      prints `cannot release: tracked files have uncommitted changes` and
      exits 7. The same goes for a change outside the Project root.
- [x] With only an untracked file, it releases, and that file stays untracked.
- [x] When `v0.2.0` exists, on a commit or on a tree, it prints
      `cannot release: tag v0.2.0 already exists` and exits 7.
- [x] After each refusal, `HEAD`, the tags, the index and both files are
      unchanged.
- [x] With nothing to release, it exits 4 and creates no commit or tag.

Dry run

- [x] `--release --dry-run` prints the output of `--dry-run`, then
      `would commit chore(release): v0.2.0` and `would tag v0.2.0`, and exits 0.
      `HEAD`, the tags, the index and both files are unchanged.
- [x] It exits 7 with the same message as a real run for a shallow clone, a
      detached `HEAD`, uncommitted changes and an existing tag, and prints no preview.

Failures

- [x] With a `pre-commit` hook that prints two lines to stderr and exits 1, it
      prints both lines, then `notch: git commit failed: exit code 1`, and exits 5.
      `HEAD`, the tags, the index and both files are as before.
- [x] The same failure with no `CHANGELOG.md` beforehand leaves none behind,
      in the work tree or in the index.
- [x] After the hook is removed, the same command releases.
- [x] When creating the tag fails (`tag.gpgSign` on, with a signing program that
      fails), the release commit stays, there is no tag, both files hold the new
      Version, and it exits 5. Once signing works, the printed `git tag` command
      creates the tag.
- [x] When writing `notch.toml` fails after `CHANGELOG.md` was written (through
      the file-writing seam), `CHANGELOG.md` is restored, no commit is made, and
      it exits 6.
- [x] When restoring a file fails (through the same seam), it prints
      `notch: cannot restore <path>: <reason>`, still restores the other file,
      and keeps the original exit code.
