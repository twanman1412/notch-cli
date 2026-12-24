# Plan: Self-hosting

- **Spec:** [0005](../specs/0005-self-hosting.md)
- **Branch:** `build/self-hosting`
- **Status:** In progress

## Tree

```
core ─┬─► A (install script) ────┐
      ├─► B (Makefile) ──────────┤
      ├─► C (CI workflow) ───────┼─► integration
      ├─► D (release workflows) ─┤
      └─► E (docs and hooks) ────┘
```

No task needs another: B, C and D use only the install script's interface, which
the spec's Contract fixes.

## Core contract

- **Files:** `notch.toml`, `CMakeLists.txt`, `src/notch/version.h.in`,
  `.clang-format-version`, `scripts/platform.sh`, `scripts/package.sh`,
  `tests/CMakeLists.txt`, and stubs for `scripts/install-notch.sh` and
  `tests/install_notch_test.sh`, which then belong to A. Deletes `nx.json`,
  `project.json`, `package.json` and `package-lock.json`.
- **Verify:** `cmake -S . -B build/debug -G Ninja && cmake --build build/debug`,
  without notch on the `PATH`. Then with `n=./build/debug/notch`: `$n project`,
  `$n run test`, `$n run lint` and `$n run package` exit 0. After setting only the
  Version in `notch.toml` to `1.2.3-rc.1`, `$n run build` gives a
  `$n --version` that prints `notch 1.2.3-rc.1`. Put the Version back.
- [x] Done

From here until B, C and D land, the Makefile and the workflows are broken on this
branch. Tasks run Targets with a notch built from the core or the released 0.0.1.

`notch.toml`, tried with the released 0.0.1:

```toml
[project]
name = "notch"
version = "0.0.1"
description = "Project-agnostic project manager: run targets and version automatically from Conventional Commits"

[targets.build]
description = "Debug build of notch and its tests, warnings as errors"
command = [
    '''[ "$OS" = Windows_NT ] || export CMAKE_GENERATOR="${CMAKE_GENERATOR:-Ninja}"; cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug -DNOTCH_WARNINGS_AS_ERRORS=ON''',
    "cmake --build build/debug --config Debug",
]

[targets.test]
description = "Run every test"
command = "ctest --test-dir build/debug --build-config Debug --output-on-failure"
depends_on = ["build"]

[targets.lint]
description = "Check formatting with clang-format"
command = '''clang-format --dry-run --Werror $(find src tests -name '*.cc' -o -name '*.h')'''

[targets.format]
description = "Format every source file"
command = '''clang-format -i $(find src tests -name '*.cc' -o -name '*.h')'''

[targets.package]
description = "Release build, archived in dist/ with a checksum"
command = "bash scripts/package.sh"

[targets.clean]
description = "Remove build/ and dist/"
command = "rm -rf build dist"
```

The generator can't go in `env`, which would override a `CMAKE_GENERATOR` the
user has set. Only the configure Step needs it.

**The Version line** is exactly `version = "<Version>"`, at the start of its line,
and is the only such line in the file. `notch version` keeps it that way. Shell code
reads it with `sed -n 's/^version = "\(.*\)"$/\1/p' notch.toml`.

`CMakeLists.txt` reads the same line with `file(STRINGS … REGEX)`, stops with a
clear `FATAL_ERROR` when there is none, and adds `notch.toml` to
`CMAKE_CONFIGURE_DEPENDS`. `project(VERSION)` takes only `X.Y.Z`, so it gets that
part, and `version.h.in` uses the full `@NOTCH_VERSION@`.

`scripts/platform.sh`, sourced by `package.sh` and `install-notch.sh`:

```bash
# Prints the platform this runs on as <os>-<arch>, as release archives are named:
# linux-x86_64, macos-arm64, windows-x86_64. An unknown system keeps its own name.
detect_platform() { … }   # detect_target, moved from package.sh
```

`scripts/package.sh` sources it, reads the Version line, and exports
`CMAKE_GENERATOR` with the same default as `build` (`${OS:-}`, because of
`set -u`). `NOTCH_TARGET` and the archives stay as they are.

`.clang-format-version` holds `23.1.5`.

`tests/CMakeLists.txt` registers `add_test(NAME InstallNotchTest COMMAND bash
"${CMAKE_CURRENT_SOURCE_DIR}/install_notch_test.sh")`, except on Windows, where
`bash` may be WSL's. The CI jobs cover the script there. The stub test exits 0, and
the stub script prints `install-notch: not implemented` on stderr and exits 1. Both
are executable.

## Tasks

### A. The install script installs a released notch

- **Needs:** core
- **Owns:** `scripts/install-notch.sh`, `tests/install_notch_test.sh`
- **Brief:** Implement the spec's `scripts/install-notch.sh` section, with its
  Decisions, in bash that also runs on macOS's bash 3.2 and Git for Windows.
  - Latest: `curl -fsLI -o /dev/null -w '%{url_effective}'
    https://github.com/twanman1412/notch-cli/releases/latest` ends in
    `/tag/v<Version>`. Check curl's exit code too: when GitHub is unreachable it
    still prints the URL it was given. No GitHub API, which has a rate limit.
  - Download `releases/download/v<Version>/notch-v<Version>-<platform>.tar.gz`
    (`.zip` on Windows), then the same URL with `.sha256`. curl stays silent, so
    stderr holds only our line. Refuse an unknown platform before any download.
  - Compare the first field of the `.sha256` file with `sha256sum`, or
    `shasum -a 256` where that is missing. Archives hold
    `notch-v<Version>-<platform>/bin/notch[.exe]`. Unpack `.zip` with `unzip`.
  - Put the new notch in the install folder under a temporary name, run it with
    `--version` there, then `mv` it over the old one. A trap removes the temporary
    file and folder on every exit. The old notch stays until that `mv`.

  The test runs offline, with a temporary `HOME`. It puts a fake `curl` on the
  `PATH` that serves archives it built from a small shell script named `notch`, and
  a fake `uname` for other platforms. Cover every install script criterion that
  can be checked offline, and both failures in the Decisions. After each failure,
  check the exit code, that stderr is exactly one line, that the installed notch is
  byte for byte the same, and that no temporary file is left.
- **Verify:** `bash tests/install_notch_test.sh`. Then for real, with
  `NOTCH_INSTALL_DIR` in a temporary folder: without `NOTCH_VERSION`, with `0.0.1`,
  with `999.0.0`, and with `https_proxy=http://127.0.0.1:9`.
- [x] Done

### B. The Makefile only sets up

- **Needs:** core
- **Owns:** `Makefile`
- **Brief:** Keep one target, `dev-setup`, as the default goal. In order: set
  `core.hooksPath` to `.githooks`, run `scripts/install-notch.sh`, then print the
  spec's warnings as `warning: …` lines on stderr. A failed install stops make; a
  warning never does. The install folder is `NOTCH_INSTALL_DIR`, or
  `~/.local/bin` when that is unset or empty. Read the expected clang-format
  version from `.clang-format-version`, compare it exactly, and keep the `pipx`
  hint. A missing clang-format gives only the missing-tool warning. Drop
  everything else, `help` and `print-clang-format-version` included.
- **Verify:** in a scratch clone with a fake install script that prints one line:
  `make` and `make dev-setup` print the same and exit 0; each warning appears when
  its cause is there and not otherwise; with the core's failing stub, make fails
  and `core.hooksPath` is set.
- [x] Done

### C. CI runs the Targets with notch

- **Needs:** core
- **Owns:** `.github/workflows/ci.yml`
- **Brief:** Remove the Node steps, `npm ci`, `NX_NO_CLOUD` and the Windows make
  step. Both jobs get this step, the same as in D:

  ```yaml
  - name: Install notch
    env:
      NOTCH_VERSION: ${{ vars.NOTCH_VERSION }}
      NOTCH_INSTALL_DIR: ${{ runner.temp }}/notch
    run: |
      bash scripts/install-notch.sh
      echo "$NOTCH_INSTALL_DIR" >> "$GITHUB_PATH"
  ```

  `lint` installs `clang-format==$(cat .clang-format-version)` with pipx and runs
  `notch run lint`. `build-test` keeps `lukka/get-cmake` and runs `notch run test`.
  Job names, the matrix, triggers and permissions don't change.
- **Verify:** `actionlint .github/workflows/ci.yml`
- [x] Done

### D. The release flow runs on notch

- **Needs:** core
- **Owns:** `.github/workflows/release-pr.yml`, `.github/workflows/release.yml`
- **Brief:** Remove the Node, npm, Nx and make parts. Jobs that run notch get the
  `Install notch` step from C.

  `release-pr.yml`: after `git checkout -B release/next`, run `notch version` and
  keep its exit code (the step runs with `bash -e`). On 4, set `changed=false` and
  end successfully. On anything else but 0, exit with that code. Nothing is pushed in
  either case. On 0, the new Version is what follows ` -> ` in its output. Stage
  only `notch.toml` and `CHANGELOG.md`; the rest stays.

  `release.yml`:
  - `tag` reads the Version line with `sed`, so it needs no notch, and adds
    `--draft` to `gh release create`.
  - `binaries` runs `notch run package` with `NOTCH_TARGET`, then a separate step
    uploads `dist/*.tar.gz`, `dist/*.zip` and `dist/*.sha256` (with `nullglob`)
    with `gh release upload --clobber`, so a rerun works.
  - `publish` needs `tag` and `binaries`, and runs `gh release edit "$TAG"
    --draft=false --latest` with `GH_REPO` set, since it has no checkout.
  - `back-merge` needs `tag` and `publish`. Its message becomes
    `Merge v$VERSION back into develop`.

  Update the comments at the top of both files.
- **Verify:** `actionlint` on both files. Then rehearse the `release-pr` script in
  a scratch clone with a local bare remote and a fake `notch` that exits 0, 4 and 5:
  only 0 changes the remote, with a commit of just the two files. With the released
  0.0.1 and an extra `feat` commit, the pull request body is the new section.
- [x] Done

### E. Docs and hooks describe the new way

- **Needs:** core
- **Owns:** `README.md`, `AGENTS.md`, `.gitignore`, `.githooks/commit-msg`,
  `.githooks/pre-commit`
- **Brief:**
  - `README.md`, Getting started: drop Node.js from the requirements; show
    `make dev-setup`, `notch run build` and `./build/debug/notch --version`; say that
    `notch project` lists the Targets, and that a plain `cmake` build works without
    notch.
  - `AGENTS.md`: the intro no longer names Nx. Replace the Make targets table with
    the Targets from `notch.toml`, plus `make dev-setup`. Add `notch.toml` to
    "Where things are" as the only place the Version is written. In Branch flow,
    the GitHub release is a draft until every archive is there, and the back-merge
    comes last. Mention the `NOTCH_VERSION` repository variable as the way back.
  - `.gitignore`: drop `/node_modules/` and `/.nx/`.
  - Hooks: `commit-msg` names `notch version` instead of nx, and `pre-commit`
    suggests `notch run format`. Behaviour doesn't change.
- **Verify:** `git grep -niE '\b(nx|npm|npx)\b|nx_|node\.?js|node_modules|setup-node|package(-lock)?\.json'`
  on the owned files finds nothing. Every command in `README.md` runs.
- [x] Done

## Integration

- **Wires:** nothing new; it runs the parts together. It also removes the ignored
  leftovers `node_modules/` and `.nx/` from the working copy, because without their
  `.gitignore` lines they would show up as untracked.
- **Verify:**

  | Criteria | How |
  |---|---|
  | Project | In a fresh clone, with a temporary `HOME` and no Node on the `PATH`: `make dev-setup`, `notch project`, `notch run test`, `lint` (also with a badly formatted file, then `format`), `package`, and `clean` twice. The Version change from the core's Verify. A plain `cmake` build without notch. E's `git grep` on the whole repository, outside `docs/` and `CHANGELOG.md`. |
  | Install script | `ctest --test-dir build/debug -R InstallNotchTest`, and A's real runs. For the four platforms: push the branch with a temporary workflow that runs the script twice on each runner of `release.yml`'s matrix, without variables and with a new `NOTCH_INSTALL_DIR`. Remove it once it is green. |
  | Setup | B's Verify, with the real script |
  | CI | The CI run of the pushed branch. For `NOTCH_VERSION`, ask the user before setting the repository variable; remove it afterwards. |
  | Release | Before the merge, only D's rehearsal. These criteria are checked on GitHub: "nothing to release" on the merge into `develop`, the others at the next release. |

- [ ] Done

The Release criteria therefore stay unticked in the spec when this branch lands.
This branch lands as a `build` commit, which asks for no Bump, so the first real
release comes with the next `feat`, `fix` or `perf`.

## Deviations

- **D, `tag` can be rerun.** It reuses a Version tag that already marks the merge
  commit, fails when the tag marks another commit, and creates the draft only when
  the tag has no release yet.
- **A, one more failure reason:** `cannot create a temporary folder`, when `TMPDIR`
  can't be used. It isn't in the spec yet, and no test covers it.
- **A, a temporary folder instead of a temporary file** in the install folder, so
  that the new notch is called `notch.exe` on Windows when it is tried.
- **A, Windows unpacks with `System32/tar.exe`** instead of `unzip`, which GitHub's
  Windows runner doesn't have. Found and fixed during integration.
- **Integration didn't repeat D's rehearsal** of the `release-pr` script, because a
  permission check denied it. The workflow hasn't changed since D ran it.
