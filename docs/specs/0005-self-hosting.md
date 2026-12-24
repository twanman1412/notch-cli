# 0005. Self-hosting

- **Status:** Implemented
- **Date:** 2026-12-24

## Problem

notch runs a Project's Targets and versions it from Conventional Commits, but
its own repository uses Nx for both. That hurts in three ways:

- Contributors need Node, `npm ci` and a `package.json` to build a C++ program.
- The Version lives in `package.json`, so notch's own repository isn't a Project.
- Nobody uses `notch run` and `notch version` daily, so their bugs and rough
  edges only show up at users.

## Behaviour

notch's repository is a Project. Its `notch.toml` holds the Version and the
Targets, and Nx, Node and npm are gone.

A contributor sets up once, then uses notch:

```console
$ make dev-setup
installed notch 0.0.1 in /home/dev/.local/bin
$ notch run test
> build: cmake ...
> test: ctest ...
```

CI installs the latest published notch with the same script, and runs the same
Targets. The release flow keeps its shape, but runs on notch:

1. Each push to `develop` runs `notch version` on `release/next`, commits the
   result, and opens or updates the pull request into `master`. When there is
   nothing to release (exit code 4), the job succeeds and changes nothing.
2. Merging that pull request tags `v<Version>` and creates a **draft** GitHub
   release.
3. Each platform builds its archive with `notch run package` and uploads it to
   the draft.
4. Once every archive is there, the GitHub release is published as the latest.
5. Only then is `master` merged back into `develop`.

If the latest release turns out to be broken, a maintainer sets the GitHub
repository variable `NOTCH_VERSION` to an earlier Version. CI then uses that one,
without a commit, until the variable is removed.

## Out of scope

- A reusable GitHub Action or container image that provides notch. That is a
  later project.
- New or changed behaviour in notch itself. Everything here works with the
  released 0.0.1.
- Replacing the cache Nx kept for `test` and `lint`.
- Running CI's Targets with the notch that was just built.
- Installing notch on platforms without a release archive, and offering the
  install script to users of other Projects.
- Rewriting the existing `0.0.1` section of `CHANGELOG.md`.

## Contract

### `notch.toml`

`[project]` has `name = "notch"`, the current Version and the description from
`package.json`. The Targets:

| Target    | Does                                                      | Depends on |
|-----------|-----------------------------------------------------------|------------|
| `build`   | debug build of notch and its tests, warnings as errors    |            |
| `test`    | runs every test                                           | `build`    |
| `lint`    | checks formatting with clang-format                       |            |
| `format`  | formats every source file                                 |            |
| `package` | release build, archived in `dist/` with a checksum        |            |
| `clean`   | removes `build/` and `dist/`                              |            |

Build output stays in `build/debug`, `build/release` and `dist/`, and the
archive names don't change. `build` and `package` use Ninja unless
`CMAKE_GENERATOR` is set, except on Windows, where CMake picks. Steps are written
for `sh`; on Windows that means Git for Windows with `sh.exe` on the `PATH`.

`notch.toml` is the only place the Version is written. CMake reads it from there
for `notch --version`, and `scripts/package.sh` for the archive name. CMake
configures again when the file changes. A plain `cmake` build needs no notch.

### `scripts/install-notch.sh`

Installs a released notch. It takes no arguments and needs no GitHub login.

| Variable            | Meaning                                                              |
|---------------------|----------------------------------------------------------------------|
| `NOTCH_VERSION`     | the Version to install, without `v`; empty or unset means the latest published release |
| `NOTCH_INSTALL_DIR` | the folder that gets the executable; defaults to `~/.local/bin`, and is created when missing |

It works out the platform, downloads that archive and its `.sha256` file, checks
the archive, and puts `notch` (`notch.exe` on Windows) in the folder, replacing
one that is there. On success it prints `installed notch <Version> in <folder>`
and exits 0.

Any failure prints one `install-notch: <reason>` line on stderr, exits 1, and
leaves an existing notch as it was:

| Problem                                   | Reason                                              |
|-------------------------------------------|-----------------------------------------------------|
| no archive exists for this platform       | `no release for <os>-<arch>; build from source with cmake` |
| the latest release can't be found         | `cannot find the latest release`                    |
| the download fails                        | `cannot download <url>`                             |
| the checksum differs                      | `checksum mismatch for <archive>`                   |
| the downloaded notch doesn't start        | `the downloaded notch does not run on this machine` |

The platforms are `linux-x86_64`, `linux-arm64`, `macos-arm64` and `windows-x86_64`.

### `Makefile`

Only `dev-setup` is left, and plain `make` runs it. It installs notch with the
script, sets the git hooks path, and warns when:

- the install folder isn't on the `PATH`;
- `cmake`, `ninja` or `clang-format` is missing;
- clang-format isn't the expected version.

### `.clang-format-version`

One line with the clang-format version that lint expects. `make dev-setup` and
the CI lint job both read it.

### Workflows

- Every job that needs notch runs `scripts/install-notch.sh`, with
  `NOTCH_VERSION` from the repository variable of that name, and adds the folder
  to the `PATH`.
- `ci.yml`: `lint` runs `notch run lint`; `build-test` runs `notch run test`,
  which builds first. Job names and the platform matrix don't change.
- `release-pr.yml`: `notch version` replaces both `nx release` commands. Exit 0
  goes on, exit 4 ends the job successfully, and any other code fails it. The
  commit message stays `chore(release): v<Version>`, and the pull request body
  stays the newest section of `CHANGELOG.md`.
- `release.yml`: the jobs run as `tag` → `binaries` → `publish` → `back-merge`.
  `tag` creates the draft, and `publish`, which is new, publishes it. The upload
  is a workflow step, not a Target. The back-merge commit message becomes
  `Merge v<Version> back into develop`.

### Removed

`nx.json`, `project.json`, `package.json`, `package-lock.json`, every Node step
and `NX_*` variable in the workflows, and the Node and Nx entries in
`.gitignore`. `README.md`, `AGENTS.md` and code comments describe the new way.

## Decisions

- **The latest release, not a pinned one or a build from source.** notch's own
  repository then always tries the newest release, with no pin to raise. Building
  from source would write the build steps twice, and a bug on `develop` could
  block its own release. The cost: an old commit is built with a newer notch than
  it was written for, and new notch features work here only after a release.
- **Draft, then publish.** GitHub leaves drafts out of "latest". Otherwise every
  job that runs between creating the release and uploading its archives, the
  archive builds included, would find a latest release with nothing to download.
  Users never see an incomplete release either.
- **Back-merge last.** It comes after `publish`, so CI on the back-merge already
  uses the new notch.
- **`NOTCH_VERSION` as the way back.** Without it, a broken release could block
  the release of its own fix.
- **notch goes in `~/.local/bin`**, so one notch serves every Project without
  sudo. Running `make dev-setup` again updates it.
- **The Makefile only sets up.** notch is the one interface to the Targets, and
  Windows CI no longer needs make.
- **Plain `notch version` in the release pull request**, not `--release`: the tag
  has to wait for the merge ([spec 0004](0004-release-with-notch-version.md)).
- **The upload is not a Target.** It only makes sense in CI, with a token.
- **The back-merge message is not a Conventional Commit**, so notch skips it.
  As `chore(release): …` it could be listed in the next Changelog section.
- **notch's Bump rules apply.** Nx made `0.0.1` out of five `feat` commits. From
  now on a `feat` gives `0.1.0`, and a breaking change gives `1.0.0`. The
  Changelog lists every commit type.
- **The checksum guards against a damaged download, not an attacker**, since it
  comes from the same release as the archive.
- **Assumption:** `make dev` goes away without a replacement, because `notch run`
  can't pass arguments on. Run `./build/debug/notch` after `notch run build`.
- **Other install failures.** The script has three more reasons besides the table:
  `cannot create a temporary folder`, when `TMPDIR` can't be used;
  `cannot unpack <archive>`; and `cannot install in <folder>`, when the folder can't
  be created or written, or a running notch can't be replaced on Windows. A missing
  `.sha256` file is `cannot download <url>`. An unknown platform is refused before
  anything is downloaded.
- **Windows unpacks with its own `System32/tar.exe`**, because GitHub's Windows
  runner has no `unzip`.
- **How the Version is read.** CMake and the scripts look for the one line
  `version = "<Version>"` in `notch.toml`, since neither has a TOML parser.
  `notch version` keeps that form. `notch --version` prints the whole Version, a
  prerelease part included.
- **A failed install fails `make dev-setup`**, unlike its warnings. The hooks path
  is set first, so on a platform without an archive that part still works.
- **CI installs notch in a temporary folder** through `NOTCH_INSTALL_DIR`, because
  one path then works on every runner, Windows included.
- **The `tag` job can be rerun.** It reuses a Version tag that is on the same
  commit, and fails when the tag marks another commit. It creates the draft only
  when the tag has no GitHub release yet.
- **Known limitation: a failed archive build holds up the rest.** The release stays
  a draft and `develop` gets no back-merge. Rerun the failed jobs before
  merging more into `develop`; until then `develop` still has the old Version, and
  the release pull request would propose the same Version again.
- **Known limitation: old Linux systems.** The 0.0.1 Linux binary needs glibc 2.38.
  On older systems the script says that it doesn't run; build from source there.

## Acceptance criteria

Project

- [x] `notch project` in the repository exits 0 and lists exactly the Targets
      `build`, `clean`, `format`, `lint`, `package` and `test`.
- [x] In a fresh clone without Node on the `PATH`, `make dev-setup` and then
      `notch run test` succeed with the released 0.0.1.
- [x] `notch run lint` exits 0 on formatted sources, and 1 when a source file is
      badly formatted. `notch run format` then fixes it.
- [x] `notch run package` creates `dist/notch-v<Version>-<platform>.tar.gz` (`.zip`
      on Windows) and its `.sha256` file, with the Version from `notch.toml`.
- [x] `notch run clean` removes `build/` and `dist/`, and succeeds when neither exists.
- [x] After only the Version in `notch.toml` changes, `notch run build` gives a
      `./build/debug/notch --version` that prints the new Version.
- [x] A plain `cmake -S . -B <folder>` and `cmake --build <folder>` succeed
      without notch on the `PATH`.
- [x] Outside `docs/` and `CHANGELOG.md`, no tracked file mentions Nx, npm, Node.js
      or `package.json`, and the four removed files are gone.

Install script

- [x] Without variables, it installs the latest published release in
      `~/.local/bin`, prints the `installed` line and exits 0.
- [x] `NOTCH_VERSION=0.0.1` installs 0.0.1, and an empty `NOTCH_VERSION` the latest.
- [x] `NOTCH_INSTALL_DIR` set to a folder that doesn't exist creates it and
      installs there.
- [x] A second run replaces the installed notch and exits 0.
- [x] `NOTCH_VERSION=999.0.0`, a wrong checksum, an unknown platform, an
      unreachable GitHub and a binary that doesn't start each print their line
      from the table, exit 1, and leave the installed notch as it was.
- [x] It works on each of the four platforms, on GitHub's runners.

Setup

- [x] `make` and `make dev-setup` do the same, and set `core.hooksPath` to `.githooks`.
- [x] It warns when the install folder isn't on the `PATH`, when a tool is
      missing, and when clang-format's version differs from
      `.clang-format-version`, and still exits 0.

CI

- [x] `lint` and `build-test` pass on every platform, and their logs show the
      Targets being run by notch.
- [x] With the repository variable `NOTCH_VERSION` set to `0.0.1`, CI installs
      0.0.1.

Release

- [ ] A push to `develop` with a `feat` since the Version tag opens or updates the
      pull request, which changes only `notch.toml` and `CHANGELOG.md`. Its title is
      `chore(release): v<Version>` and its body is the new Changelog section.
- [ ] A push with nothing to release leaves the job green, and `release/next` and
      its pull request as they were.
- [ ] When `notch version` exits with anything but 0 or 4, the job fails and
      pushes nothing.
- [ ] After the release pull request merges, the GitHub release stays a draft until
      all four archives and their checksums are attached. Then it is published as
      the latest.
- [ ] When one archive build fails, the release stays a draft and there is no
      back-merge. Rerunning the failed jobs finishes the release.
- [ ] `master` is merged into `develop` only after publishing, and the next
      Changelog section doesn't list that merge.
