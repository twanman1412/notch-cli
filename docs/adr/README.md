# Architecture decisions

| ADR | Status | Summary |
|-----|--------|---------|
| [0001 Parse the Project file with toml++](0001-parse-toml-with-tomlplusplus.md) | Accepted | notch parses notch.toml with toml++, pinned via FetchContent, because it reports the source position of every node. |
| [0002 Start Step processes with notch's own platform layer](0002-start-step-processes-with-own-platform-layer.md) | Accepted | notch starts Steps through its own fork/execve and CreateProcessW layer, not reproc or std::system, to keep exact control of cwd, env, signals and the console. |
| [0003 Read git history through the git CLI](0003-read-git-history-through-the-git-cli.md) | Accepted | notch runs the `git` program with captured, machine-readable output instead of linking libgit2, so it sees repositories exactly as the user's git does, with no new build dependency. |
