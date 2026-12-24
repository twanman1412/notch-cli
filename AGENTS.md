# notch

A project-agnostic project manager CLI in C++20: it runs a project's targets
and versions releases from Conventional Commits. CMake builds it, and a released
notch runs its Targets and versions it.

Follow CODING_STANDARDS.md for all code.

## Where things are

| File                 | Holds                                                         |
|----------------------|---------------------------------------------------------------|
| `notch.toml`         | the Project file: the Targets, and the only place the Version is written |
| `CODING_STANDARDS.md` | how code is written here; `clang-format` enforces the layout |
| `ARCHITECTURE.md`    | the module map (written by the `explore-codebase` skill)      |
| `GLOSSARY.md`        | the domain language (kept by the `glossary` skill)            |
| `docs/specs/`        | feature specs and their index, `docs/specs/README.md`         |
| `docs/adr/`          | architecture decisions and their index, `docs/adr/README.md`  |

Sources live in `src/` (`src/notch/` is the library, `src/main.cc` the
executable), the install and packaging scripts in `scripts/`, and tests in `tests/`.
CTest runs the tests: GoogleTest for the C++ code and, except on Windows, a bash
script for `scripts/install-notch.sh`.

## Branch flow

- `master` holds released code. Only the release pull request lands there, as a merge commit.
- `develop` holds integrated work. Feature branches `<type>/<kebab-summary>` start
  from `develop` and land on it as one squash commit with a Conventional Commit message.
- Releases are automated. Each push to `develop` rebuilds `release/next` with the
  new Version and Changelog section, and opens or updates its pull request into `master`.
  A push with nothing to release changes nothing.
  Merging that pull request tags `v<Version>` and creates a draft GitHub release. Once
  every archive is attached, the release is published, and only then is `master` merged
  back into `develop`. Never edit the Version, `CHANGELOG.md` or tags by hand.
- CI installs the latest released notch. If that release is broken, set the GitHub
  repository variable `NOTCH_VERSION` to an earlier Version, and remove it once a fixed
  release is out.

## Targets

notch runs its own repository. `make dev-setup` installs the latest released notch
in `~/.local/bin`, sets the git hooks path and checks the toolchain. Run it again
to update notch. The Targets are declared in `notch.toml`:

| Target              | Does                                                     |
|---------------------|----------------------------------------------------------|
| `notch run build`   | debug build of notch and its tests, warnings as errors   |
| `notch run dev`     | runs the notch you just built, after `build`             |
| `notch run test`    | runs every test, after `build`                           |
| `notch run lint`    | checks formatting with clang-format                      |
| `notch run format`  | formats every source file                                |
| `notch run package` | release build, archived in `dist/` with a checksum       |
| `notch run clean`   | removes `build/` and `dist/`                             |

`notch run dev -- <arg>...` builds notch and runs it with those arguments. Until a
release has this feature, use `./build/debug/notch run dev -- <arg>...` after
`notch run build`.
