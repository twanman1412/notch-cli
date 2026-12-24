# 0003. Version from Conventional Commits

- **Status:** Implemented
- **Date:** 2026-12-24

## Problem

A Project's Version sits in `notch.toml` (spec 0001), but notch can't move it.
Each time a developer releases, they work out the next Version by hand from
what changed. Or they bring in a tool tied to one ecosystem, such as nx release,
semantic-release or release-please, which brings its own manifest and runtime
with it. notch itself does this: its release workflow runs `nx release` and
needs Node and a `package.json` only for that. Working out the Version by hand
is easy to get wrong (a breaking change shipped as a patch). A per-ecosystem
tool defeats the point of a project manager that doesn't depend on the language.

## Behaviour

`notch version` reads the Conventional Commits since the Version tag. It works
out the Bump from them, writes the next Version into `notch.toml`, and adds a
section to `CHANGELOG.md`. It does not commit, tag or push. That is the later
Release spec.

```console
$ git log --oneline v0.1.0..HEAD
c3d4e5f docs: explain Discovery
b2c3d4e fix(run): report a missing cwd folder
a1b2c3d feat(run): stream step output
$ notch version
0.1.0 -> 0.2.0
$ git diff --stat
 CHANGELOG.md | 14 ++++++++++++++
 notch.toml   |  2 +-
```

The new section of `CHANGELOG.md`:

```markdown
## 0.2.0 (2026-12-24)

### Features

- **run:** stream step output (a1b2c3d)

### Bug fixes

- **run:** report a missing cwd folder (b2c3d4e)

### Documentation

- explain Discovery (c3d4e5f)
```

`--dry-run` prints the same line, then a blank line and the section, and
writes nothing. When nothing since the Version tag asks for a Bump (only
`docs`, `chore` and the like, or no commits at all), notch changes nothing and
exits 4:

```console
$ notch version
notch: no releasable commits since v0.2.0
$ echo $?
4
```

A CI job can then run `notch version`, and on exit 0 commit and open a release
pull request.

## Out of scope

- Committing, tagging, pushing and publishing a Release. That is a later spec.
- Making prerelease Versions (`--preid rc`). A prerelease Version already in
  `notch.toml` only graduates (see Contract).
- Forcing a Bump or a Version (`--bump major`, `notch version 2.0.0`).
- A configurable tag pattern, changelog path or section names, and any new
  `notch.toml` key.
- Links in the Changelog (to commits, compares or issues), and author names.
- Several Projects in one repository with their own tags (`notch@1.2.0`).
- Revert handling: a `revert:` commit is listed, but doesn't cancel the commit
  it reverts.
- Replacing `nx release` in notch's own release workflow. That can follow
  once this lands.

## Contract

### Command line

```
Usage: notch [--help] [--version] [-f|--file <path>] <subcommand>

Subcommands:
  project             print the Project as notch understands it
  run <target>...     run targets and their dependencies
  version [--dry-run] bump the Version from Conventional Commits
```

`--file` works as for `notch project`. New exit codes in `src/notch/cli.h`:

| Constant               | Value | Meaning                                                         |
|------------------------|-------|-----------------------------------------------------------------|
| `kExitNothingToRelease` | 4    | no commit since the Version tag asks for a Bump; nothing written |
| `kExitGit`             | 5     | git is missing, the Project isn't in a repository, it has no commits, or a git command failed |
| `kExitWrite`           | 6     | `notch.toml` or `CHANGELOG.md` couldn't be written, or the local date couldn't be read |

`notch version` checks and acts in this order, and stops at the first failure:

1. **Arguments.** Only `--dry-run` is accepted, at most once. Anything else
   prints `notch: version takes only --dry-run, got '<arg>'`, then usage, and
   exits 2.
2. **Project.** Loaded as in spec 0001. Any problem exits 3.
3. **Repository**, all through `git` run in the Project root (ADR 0003):
   - no `git` on the `PATH`: `notch: git not found on PATH`, exit 5;
   - the Project root isn't in a work tree: `notch: <root> is not in a git repository`, exit 5;
   - `HEAD` doesn't resolve to a commit: `notch: the repository has no commits`, exit 5;
   - any other git command exits non-zero: `notch: git <subcommand> failed: <first line of git's stderr>`, exit 5.
4. **Commits.** The Version tag is `v<Version>`, with the Version exactly as
   written in `notch.toml`. If `refs/tags/v<Version>` names a commit, the
   commits counted are those reachable from `HEAD` but not from that tag.
   Otherwise every commit reachable from `HEAD` counts. Either way, a commit
   only counts if it changes a path under the Project root
   (`git log --full-history -- <root>`).
   Commits come newest first, as `git log` gives them.
5. **Parse.** Each counted commit is parsed as a Conventional Commit. A commit
   that doesn't parse is skipped. With `--dry-run`, each skipped commit prints
   `notch: skipping <short hash>: not a Conventional Commit: <first line>` on
   stderr.
6. **Bump.** The Bump is the highest level any parsed commit asks for. If
   there is none, print `notch: no releasable commits since v<Version>` on
   stderr (`... since the first commit` when there is no Version tag) and exit 4.
   This happens with or without `--dry-run`.
7. **Output.** Print `<old> -> <new>` on stdout. With `--dry-run`, also print a
   blank line and the Changelog section, then exit 0.
8. **Write.** Both new file contents are built in memory first. `CHANGELOG.md`
   is written first, then `notch.toml`. Each write goes to a temporary file in
   the same folder, which is then renamed over the original. A failure prints
   `notch: cannot write <path>: <reason>`. If `CHANGELOG.md` was already
   written, notch also prints `notch: <path> was already written`. Then it
   exits 6.

### Conventional Commit parsing

Following Conventional Commits 1.0.0, a message parses when its first line is
`<type>[(<scope>)][!]: <subject>`:

- `type`: one or more ASCII letters, matched case-insensitively and kept in
  lowercase.
- `scope`: optional, one or more characters other than `(`, `)` and newline,
  between parentheses.
- `!`: optional, and marks a breaking change.
- `: ` is a colon and at least one space. The `subject` is the rest of the
  line with surrounding whitespace trimmed, and must not be empty.

A footer line, after the first blank line, that starts with
`BREAKING CHANGE: ` or `BREAKING-CHANGE: ` (case-sensitive) also marks a
breaking change. Its note runs from after the token to the next blank line, the
next footer line or the end of the message, with lines joined by one space. A
footer line starts with a token, `BREAKING CHANGE` or one or more ASCII letters,
digits and hyphens, followed by `: ` or ` #`.

### Bump and next Version

| Commit                 | Level |
|------------------------|-------|
| breaking (any type)    | major |
| `feat`                 | minor |
| `fix`, `perf`          | patch |
| anything else          | none  |

The rules are the same in `0.x`: a breaking change takes `0.4.2` to `1.0.0`.

From `X.Y.Z` with no prerelease, the next Version is `(X+1).0.0`, `X.(Y+1).0` or
`X.Y.(Z+1)`. Build metadata is dropped (`1.0.0+build.5` + patch → `1.0.1`).
Numbers of any length are incremented without overflow.

From a prerelease `X.Y.Z-<pre>`, the Version graduates. Its own level is
patch when `Z > 0`, minor when `Z = 0` and `Y > 0`, and major otherwise. If the
Bump is at most that level, the next Version is `X.Y.Z`. If it is higher, the
Bump applies to `X.Y.Z`. So `1.0.0-rc.1` + patch → `1.0.0`, `1.0.1-rc.1` +
minor → `1.1.0`, and `1.1.0-rc.1` + major → `2.0.0`.

### Changelog section

```
## <new Version> (<YYYY-MM-DD, the local date>)

### <heading>

- **<scope>:** <subject> (<first 7 characters of the hash>)
- <subject> (<hash7>)
```

- Sections appear in this order, and only when they have entries:
  `Breaking changes`, `Features` (feat), `Bug fixes` (fix), `Performance`
  (perf), `Reverts` (revert), `Refactoring` (refactor), `Documentation`
  (docs), `Tests` (test), `Build` (build), `CI` (ci), `Styles` (style),
  `Chores` (chore). Any other type follows, sorted alphabetically, with the
  lowercase type as its heading.
- A breaking commit is listed once, under `Breaking changes`. If it has a
  breaking note, the note follows on the next line, indented two spaces.
- Within a section, entries follow commit order (newest first).
- Lines end in `\n`, and the section ends with one blank line.

Inserting it into `CHANGELOG.md`: if the file is missing, it is created as
`# Changelog\n\n<section>`. Otherwise the section goes in right before the first
line that starts with `## `. If there is no such line, it goes at the end,
after a blank line. Every other byte of the file is kept.

### Rewriting `notch.toml`

Only the `project.version` value changes. Its whole TOML string token,
quotes included, is replaced with `"<new Version>"`. Every other byte,
comments and formatting included, stays as it was.

### Modules

Names and meaning. The plan freezes exact signatures.

- `src/notch/process.h` gains `findOnPath(name)`, which returns the absolute
  path of an executable on the `PATH`, or none. It also gains
  `runCaptured(program, args, cwd)`, which runs a program directly, without the
  Shell, with stdin closed, and returns `CapturedResult { int exit_code;
  std::string out; std::string err; }`. It throws `StepStartError` when the
  program can't be started.
- `src/notch/git.h`: `Commit { std::string hash; std::string message; }`
  (full 40-character hash, full message) and `GitError` (a
  `std::runtime_error` whose `what()` is the message from step 3). It also
  holds functions to find git and the repository, check that `HEAD` resolves,
  test whether a tag names a commit, and list the commits in `since..HEAD`
  (all of `HEAD` when `since` is none) that change a path, newest first.
- `src/notch/versioning.h`, all pure:
  - `enum class Bump { kNone, kPatch, kMinor, kMajor }`, ordered.
  - `ConventionalCommit { hash, type, scope, subject, breaking, breaking_note }`,
    where scope and breaking_note are empty when absent.
  - `parseConventionalCommit(const Commit &)` returns
    `std::optional<ConventionalCommit>`.
  - `bumpFor(const ConventionalCommit &)` returns a `Bump`.
  - `nextVersion(version, Bump)` takes a valid SemVer and a Bump other than
    `kNone`, and returns the next Version.
  - `versionTag(version)` returns `"v" + version`.
  - `changelogSection(version, date, commits)` returns the section text.
  - `insertChangelogSection(existing, section)`, where `existing` is none when
    the file is missing, returns the new file text.
- `src/notch/project.h` gains `withVersion(project_file_text, new_version)`.
  It returns the text with only the version token replaced, and throws
  `ProjectError` when the text has no `project.version` string.

## Decisions

- **Version and Changelog only, no commit or tag.** This is the part every
  release flow shares, and the user stays free to review the diff. Committing,
  tagging and publishing come with the Release spec.
- **`notch version`**, named after the domain term and after
  `nx release version`. It can't clash with the `--version` flag, which is an
  option, not a Subcommand.
- **Counting starts at `v<Version>`, from `notch.toml`.** spec 0001 made the
  Project file the source of the Version and tags its record. A missing tag
  means a first release, so every commit counts.
- **Same Bump rules in 0.x.** The rules are uniform and predictable from the
  table. A breaking change in 0.x reaches 1.0.0.
- **Prerelease Versions graduate** instead of being refused or skipping
  `1.0.0`. Making prereleases is left for later.
- **Every commit type goes in the Changelog**, so it is a full record. Only
  breaking, `feat`, `fix` and `perf` decide the Bump.
- **Non-conventional commits are skipped, not refused.** Merge commits and
  history from before notch would otherwise block every release. `--dry-run`
  names them so they can be spotted.
- **Only commits under the Project root count.** It makes no difference when
  `notch.toml` sits at the repository root, and it is right when it doesn't.
- **Commits on merged branches count** (`--full-history`). Plain `git log` with a
  path leaves out a merged branch whose changes the other side already had, so
  a `feat` could be missed. A squash merge is one commit and counts once: the
  branch's own commits aren't reachable from `HEAD`.
- **A breaking note stops at the next footer**, as in Conventional Commits
  1.0.0, so `Co-Authored-By:` and the like stay out of the Changelog.
- **Distinct exit codes**: 4 for nothing to release, so CI can branch without
  parsing output; 5 for git; 6 for writes.
- **A local date that can't be read exits 6**, with `notch: cannot read the local
  time`: no Changelog section can be written without a date.
- **Known limitation: shallow clones.** In a clone without the full history or
  the Version tag, only the commits that are present count, so the next Version
  can be wrong. CI has to fetch the full history and tags first
  (`fetch-depth: 0` with `actions/checkout`).
- **No links in the Changelog**, so it works the same on any git host.
- **The git CLI, not libgit2** ([ADR 0003](../adr/0003-read-git-history-through-the-git-cli.md)).
- **Edit `notch.toml` in place** at the version token's position, which toml++
  reports ([ADR 0001](../adr/0001-parse-toml-with-tomlplusplus.md)). Writing
  the file back out from the parsed table would lose comments and layout.
- **Changelog before `notch.toml`, each one atomic.** If the second write
  fails, the Version is unchanged, so rerunning is safe apart from the
  duplicated section, which notch names.
- **Assumption:** the Changelog date is the local date when notch runs. Tests
  pass the date in through `changelogSection`.
- **Assumption:** the Changelog is written with `\n` line endings, whatever
  the existing file uses.
- **Assumption:** an existing section for the same Version isn't detected.
- **Interpretation:** "with stdin closed" means the child reads an empty stdin
  (`/dev/null`, `NUL`). A truly closed descriptor could be reused by a file git opens.
- **Interpretation:** `findOnPath` skips empty `PATH` entries, and on Windows
  looks for `<name>.exe` only. `runCaptured` reports a death by signal as
  `128 + signal`, and leaves notch's own signal handling alone: nothing has
  been written yet, so Ctrl-C may simply end notch.
- **Interpretation:** when `git rev-parse` fails but the Project root or a
  parent holds `.git`, the message is `git rev-parse failed: ...`, not
  `... is not in a git repository`. It keeps git's reason, such as dubious ownership.
- **Interpretation:** when git can't be started, or fails without writing to
  stderr, the text after `failed: ` is the start error or `exit code <n>`.
- **Interpretation:** notch overrides the user's `log.follow`,
  `log.showSignature` and log encoding settings, which would change the
  commits listed or mix other text into the output.
- **Interpretation:** a trailing `\r` is not part of a message line, and a line
  of only whitespace is blank. When a commit has several breaking footers, their
  notes are joined with one space.
- **Interpretation:** subjects, scopes and notes go into the Changelog
  verbatim, without Markdown escaping.
- **Interpretation:** the blank line that ends a Changelog section is part of
  it, so `--dry-run` prints it too. A section appended at the end adds only the
  newlines needed for one blank line before it, and none to an empty file.
- **Interpretation:** when `CHANGELOG.md` or `notch.toml` can't be read in the
  write step, that is reported as `cannot write` as well. `--dry-run` never
  opens `CHANGELOG.md`. The `<old> -> <new>` line is printed before writing, so
  it also appears when a write fails.
- **Interpretation:** a write follows symlinks and replaces the file they lead
  to, and keeps the original file's permissions.

## Acceptance criteria

Command line

- [x] `notch --help` lists `version [--dry-run]`.
- [x] `notch version extra` and `notch version --dry-run --dry-run` print the
      `version takes only --dry-run` message and usage, and exit 2.
- [x] `notch version` with an invalid `notch.toml` prints its diagnostics and exits 3.

Repository

- [x] With no `git` on the `PATH`, it prints `notch: git not found on PATH` and exits 5.
- [x] In a folder outside any repository, it prints `... is not in a git repository` and exits 5.
- [x] In a repository with no commits, it prints `notch: the repository has no commits` and exits 5.

Commits and Bump

- [x] At Version `0.1.0` with tag `v0.1.0`, and since then `feat: a` and
      `fix: b`, it prints `0.1.0 -> 0.2.0`, and `notch.toml` holds `0.2.0`.
- [x] Commits from before `v0.1.0` don't count: `feat!: x` before the tag and
      `fix: y` after it give `0.1.1`.
- [x] With no `v<Version>` tag, every commit counts. At `0.0.0`, `feat: a`
      gives `0.1.0`.
- [x] A tag for another Version (`v0.0.9` while `notch.toml` says `0.1.0`)
      is ignored, and every commit counts.
- [x] `fix: a` gives patch, `perf: a` patch, `feat: a` minor, `feat!: a` major,
      `refactor(x)!: a` major, and `fix: a` with footer `BREAKING CHANGE: b`
      major. `BREAKING-CHANGE: b` is major too. `breaking change: b` in the
      footer is not.
- [x] The highest level wins: `fix` + `feat` + `docs` gives minor.
- [x] `FEAT: a` and `Feat(Run): a` parse as `feat`.
- [x] At `0.4.2`, `feat!: a` gives `1.0.0`.
- [x] `1.0.0+build.5` + fix gives `1.0.1`. `9999999999999999999999.0.0` +
      fix gives `9999999999999999999999.0.1`.
- [x] Prerelease graduation: `1.0.0-rc.1` + fix → `1.0.0`; `1.0.0-rc.1` +
      major → `1.0.0`; `1.0.1-rc.1` + fix → `1.0.1`; `1.0.1-rc.1` + feat →
      `1.1.0`; `1.1.0-rc.1` + feat → `1.1.0`; `1.1.0-rc.1` + major → `2.0.0`.
- [x] In a repository whose `notch.toml` sits in `app/`, a `feat:` commit that
      only changes `lib/x` doesn't count, and a `fix:` that changes `app/y`
      does: the result is a patch.
- [x] After a merge commit, the merged branch's `feat:` counts even when the
      other side had already made the same change. After a squash merge, only
      the squash commit counts.

Nothing to release

- [x] With only `docs: a` and `chore: b` since `v0.1.0`, it prints
      `notch: no releasable commits since v0.1.0`, exits 4, and leaves both
      files byte-identical. A missing `CHANGELOG.md` is not created.
- [x] With no commits since the tag, it does the same.
- [x] With no tag and only non-releasable commits, the message ends in
      `since the first commit`.
- [x] `--dry-run` with nothing to release exits 4 as well.

Parsing

- [x] `Merge branch 'x'`, `wip`, `feat:a` (no space), `feat: ` (empty
      subject), `feat(): a` (empty scope) and `fe-at: a` are skipped: they
      neither Bump nor appear in the Changelog.
- [x] `--dry-run` prints one `notch: skipping <hash7>: not a Conventional
      Commit: <first line>` line on stderr for each skipped commit. Without
      `--dry-run`, no skipping lines are printed.

Dry run

- [x] `--dry-run` prints `<old> -> <new>`, a blank line and the Changelog
      section on stdout, exits 0, and leaves both files byte-identical.

Changelog

- [x] The section heading is `## <new Version> (<today, YYYY-MM-DD>)`.
- [x] Commits of types `feat`, `fix`, `docs`, `chore`, `zeta` and `alpha`
      give sections in the order Features, Bug fixes, Documentation, Chores,
      alpha, zeta. Empty sections are left out.
- [x] An entry with a scope reads `- **run:** subject (abc1234)`, and one
      without reads `- subject (abc1234)`.
- [x] A breaking `feat!:` commit appears only under Breaking changes. Its
      `BREAKING CHANGE:` note, spread over two lines, appears joined on the
      next line, indented two spaces.
- [x] A `Co-Authored-By: x` or `Refs #1` line directly below a `BREAKING CHANGE:`
      note is not part of the note.
- [x] Within a section, newer commits come first.
- [x] With no `CHANGELOG.md`, the file is created starting with `# Changelog`,
      a blank line, then the section.
- [x] With an existing `CHANGELOG.md` holding a title, an intro paragraph and
      `## 0.1.0`, the new section goes right before `## 0.1.0`, and every
      other byte is unchanged.
- [x] With an existing `CHANGELOG.md` that has no `## ` line, the section is
      appended after a blank line.

Rewriting `notch.toml`

- [x] Only the version token changes: a file with comments, odd spacing and
      `version = '0.1.0'` (a literal string) ends up with `version = "0.2.0"`,
      and every other byte is identical.
- [x] After `notch version`, `notch project` prints the new Version.

Write failures

- [x] With `CHANGELOG.md` a directory, it prints `notch: cannot write
      <path>: <reason>`, exits 6, and `notch.toml` is unchanged. (A read-only
      file doesn't count, since rename replaces it.)
- [x] When writing `notch.toml` fails after `CHANGELOG.md` was written
      (through the file-writing seam the plan defines), it prints the
      cannot-write line for `notch.toml` and
      `notch: <CHANGELOG.md path> was already written`, and exits 6.
