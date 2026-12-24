# notch

A project-agnostic project manager. notch runs a project's targets (build,
test, lint, and anything else you define) the same way in every repository,
whatever its language, and versions releases automatically from
[Conventional Commits](https://www.conventionalcommits.org/).

## Getting started

You need CMake 3.25 or later, Ninja, a C++20 compiler, and clang-format 23.

```sh
make dev-setup
notch run build
./build/debug/notch --version
```

`make dev-setup` installs the latest released notch in `~/.local/bin`, which must
be on your `PATH`, and sets up the git hooks. `notch project` lists the targets
you can run.

Building doesn't need notch itself. Plain CMake works too:

```sh
cmake -S . -B build/plain
cmake --build build/plain
```

## Installing a release

Download the archive for your platform from
[GitHub releases](https://github.com/twanman1412/notch-cli/releases), check it
against its `.sha256` file, and put `bin/notch` on your `PATH`.

## License

[MIT](LICENSE)
