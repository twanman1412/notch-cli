# notch

A project-agnostic project manager CLI in C++20: it runs a project's targets
and versions releases from Conventional Commits. CMake builds it, and Nx
orchestrates, caches and releases it.

Follow CODING_STANDARDS.md for all code.

## Where things are

| File                 | Holds                                                         |
|----------------------|---------------------------------------------------------------|
| `CODING_STANDARDS.md` | how code is written here; `clang-format` enforces the layout |
| `ARCHITECTURE.md`    | the module map (written by the `explore-codebase` skill)      |
| `GLOSSARY.md`        | the domain language (kept by the `glossary` skill)            |
| `docs/specs/`        | feature specs and their index, `docs/specs/README.md`         |
| `docs/adr/`          | architecture decisions and their index, `docs/adr/README.md`  |

Sources live in `src/` (`src/notch/` is the library, `src/main.cc` the
executable) and tests in `tests/`, using GoogleTest through CTest.

## Branch flow

- `master` holds released code. Only the release pull request lands there, as a merge commit.
- `develop` holds integrated work. Feature branches `<type>/<kebab-summary>` start
  from `develop` and land on it as one squash commit with a Conventional Commit message.
- Releases are automated. Each push to `develop` rebuilds `release/next` with the
  version bump and changelog, and opens or updates its pull request into `master`.
  Merging that pull request tags `v<version>`, creates the GitHub release with
  binaries, and merges `master` back into `develop`. Never edit versions, `CHANGELOG.md`
  or tags by hand.

## Make targets

| Target           | Does                                                     |
|------------------|----------------------------------------------------------|
| `make dev-setup` | installs npm dependencies and git hooks, checks the toolchain |
| `make dev`       | builds and runs notch: `make dev ARGS="--help"`          |
| `make build`     | debug build of notch and its tests, warnings as errors   |
| `make test`      | runs every test                                          |
| `make lint`      | checks formatting with clang-format                      |
| `make format`    | formats every source file                                |
| `make clean`     | removes build output and caches                          |
| `make package`   | release build, archived in `dist/` with a checksum       |
| `make release`   | uploads the archive to the GitHub release (CI only)      |
