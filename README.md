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
./build/debug/notch run dev -- --version
```

`make dev-setup` installs the latest released notch in `~/.local/bin`, which must
be on your `PATH`, and sets up the git hooks. `notch project` lists the targets
you can run.

`notch run dev -- <arg>...` builds notch and runs it with those arguments. Until a
release has this feature, run it with the notch you built, as above.

Any target takes arguments this way: everything after `--` is added, unchanged, to
the last step of the target. For example, `notch run test -- -R Version` runs only
the tests whose name matches `Version`.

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
