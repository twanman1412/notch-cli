# Plan: Project file

- **Spec:** [0001](../specs/0001-project-file.md)
- **Branch:** `feat/project-file`
- **Status:** In progress

## Tree

```
core ─┬─► A. value rules ──────┬─► D. loader ─┐
      ├─► B. dependency cycles ┘              │
      ├─► C. discovery ───────────────────────┼─► integration
      ├─► E. project printer ─────────────────┤
      └─► F. command line ────────────────────┘
```

A, B, C, E and F start together once the core is frozen. D starts when A and B
are done, because its tests run through the real rules (Chicago style, no fakes
for in-process collaborators).

## Core contract

Everything more than one task reads, plus stubs so the whole tree compiles and
links from the start.

- **Files:**
  - `src/notch/project.h`: exactly the spec's C++ interface (`kProjectFileName`,
    `Target`, `Project`, `Diagnostic`, `ProjectError`, `findProjectFile`,
    `loadProject`), plus one addition:
    ```cpp
    // Formats a diagnostic as one line, without a newline:
    // "<file>:<line>:<column>: <message>" when it has a position,
    // "<file>: <message>" when line is 0, and "notch: <message>" when file is empty.
    std::string formatDiagnostic(const Diagnostic &diagnostic);
    ```
    A Diagnostic with an empty `file` is a problem that isn't about the file's
    contents (only "cannot read"), which the spec prints as `notch: …`.
  - `src/notch/project.cc`: **fully implemented** (it is small and everyone's
    output depends on it): `formatDiagnostic`, and `ProjectError`, whose
    constructor stable-sorts the diagnostics by line, then column (0:0 first),
    and passes `formatDiagnostic(front)` to `std::runtime_error`. Throws
    `std::invalid_argument` on an empty vector.
  - `src/notch/project_rules.h` (internal), in `namespace notch`:
    ```cpp
    bool isValidProjectName(std::string_view name);   // ^[a-z0-9][a-z0-9_-]*$
    bool isValidTargetName(std::string_view name);    // ^[a-z0-9][a-z0-9_:-]*$
    bool isValidVersion(std::string_view version);    // SemVer 2.0.0, no leading v
    bool isValidEnvName(std::string_view name);       // ^[A-Za-z_][A-Za-z0-9_]*$
    bool isBlankStep(std::string_view step);          // true when it holds no non-whitespace character
    // Normalizes a Target's cwd. Returns the lexically normal relative path
    // (empty for "." and the like), or std::nullopt when cwd has a root
    // (absolute, or a root name such as C:) or climbs above the root.
    std::optional<std::filesystem::path> normalizeCwd(std::string_view cwd);
    ```
  - `src/notch/dependency_graph.h` (internal):
    ```cpp
    // graph maps each Target name to the Targets it depends on, in file order.
    // Callers pass only edges that name an existing Target and are not
    // self-edges. Returns one cycle per strongly connected component of more
    // than one Target, each as the path starting and ending with the
    // component's alphabetically first Target, e.g. {"a", "b", "a"}. Cycles
    // are sorted by that first Target.
    std::vector<std::vector<std::string>> findDependencyCycles(
            const std::map<std::string, std::vector<std::string>> &graph);
    ```
  - `src/notch/project_printer.h` (internal):
    ```cpp
    // Writes the `notch project` report for project to out, in the spec's format.
    void printProject(const Project &project, std::ostream &out);
    ```
  - `src/notch/cli.h`: add `constexpr int kExitProject = 3;` and update the
    `run` comment. The signature of `run` does not change; it reads the start
    folder from `std::filesystem::current_path()`.
  - Stubs, each the sole content of a file a task then owns:
    `src/notch/project_rules.cc` (every function returns `false` / `nullopt`),
    `src/notch/dependency_graph.cc` (returns `{}`),
    `src/notch/discovery.cc` (`findProjectFile` returns `std::nullopt`),
    `src/notch/project_loader.cc` (`loadProject` throws `ProjectError` with one
    positionless diagnostic `not implemented`),
    `src/notch/project_printer.cc` (prints nothing).
  - `tests/test_support.h`: header-only helpers every test task uses.
    `TempDir` (makes a unique folder under `std::filesystem::temp_directory_path()`,
    removes it on destruction; `path()`, `write(relative, content)` creating
    parent folders, `mkdir(relative)`), and `ScopedCurrentPath` (sets
    `current_path` in its constructor, restores it in its destructor).
  - Empty test files, one per task: `tests/project_rules_test.cc`,
    `tests/dependency_graph_test.cc`, `tests/discovery_test.cc`,
    `tests/project_loader_test.cc`, `tests/project_printer_test.cc`,
    `tests/project_command_test.cc`.
  - `CMakeLists.txt`: fetch toml++ with `FetchContent`, the latest v3 release
    archive pinned by URL and SHA256 as ADR 0001 says, declared `SYSTEM` so its
    headers don't trip `-Werror`; link it `PRIVATE` to `notch_core`; add every
    new `.cc` above to `notch_core`.
  - `tests/CMakeLists.txt`: add every test file above to `notch_tests`.
- **Verify:** `make build && make test && make lint` pass; the existing
  `CliTest` tests still pass; `grep -r toml src/notch/*.h` finds nothing.
- [x] Done

## Tasks

Each task's tests are GoogleTest suites in its own file, named after the file
(`ProjectRulesTest`, …), so `ctest --test-dir build/debug -R '^<Suite>\.'`
runs only them. Every task also passes `make lint`.

### A. Value rules

- **Needs:** core
- **Owns:** `src/notch/project_rules.cc`, `tests/project_rules_test.cc`
- **Brief:** Implement the six functions in `project_rules.h` against the
  spec's file-format table. Hand-written checks, no `<regex>`. Edge cases from
  the acceptance criteria:
  - project names: accept `notch`, `a`, `0`, `my_notch-2`; reject `Notch`,
    `-notch`, `my notch`, `""`, `a:b`.
  - Target names: accept `a`, `0`, `test:unit`, `build_debug-2`; reject
    `Build`, `:test`, `-x`, `a.b`, `""`.
  - Versions: accept `0.0.0`, `1.2.3`, `1.0.0-rc.1`, `1.0.0+build.5`,
    `1.0.0-alpha.1+001`; reject `v1.0.0`, `1.0`, `01.0.0`, `1.0.0-`,
    `1.0.0+`, `1.0.0-01` (numeric pre-release identifier with a leading
    zero), `1.0.0-a..b`, `""`. Follow SemVer 2.0.0's grammar exactly.
  - env names: accept `_A1`, `GTEST_COLOR`, `a`; reject `1X`, `A-B`, `""`.
  - `isBlankStep`: true for `""`, `"   "`, `"\t\n"`; false for `" x "`.
  - `normalizeCwd`: `"tests/../src"` → `src`; `"."` and `"a/.."` → empty;
    `"build"` → `build` (no folder needs to exist); `"/abs"`, `".."`,
    `"a/../../b"` → nullopt. Strip a trailing separator (`"src/"` → `src`).
- **Verify:** `make build && ctest --test-dir build/debug -R '^ProjectRulesTest\.'`
- [x] Done

### B. Dependency cycles

- **Needs:** core
- **Owns:** `src/notch/dependency_graph.cc`, `tests/dependency_graph_test.cc`
- **Brief:** Implement `findDependencyCycles`. Find strongly connected
  components (Tarjan or Kosaraju). For each component of two or more Targets,
  start a depth-first search at its alphabetically first Target, follow
  edges in the given (file) order but only into Targets of the same
  component, and stop at the first edge back to the start; the path walked,
  plus the start again, is the cycle. Must not recurse unboundedly on long
  chains; an iterative search is fine. Cases: no edges → `{}`; a chain
  `a→b→c` → `{}`; `a→b→a` → `{{"a","b","a"}}`; `b→c→a→b` declared in any
  order → `{{"a","b","c","a"}}`; two disjoint cycles → both, sorted; a
  component with two cycles through its first Target (`a→b→a`, `a→c→a`) →
  one entry; edges to names absent as keys are tolerated.
- **Verify:** `make build && ctest --test-dir build/debug -R '^DependencyGraphTest\.'`
- [x] Done

### C. Discovery

- **Needs:** core
- **Owns:** `src/notch/discovery.cc`, `tests/discovery_test.cc`
- **Brief:** Implement `findProjectFile(start)` per the spec's Discovery
  paragraph: in each folder from `start` upwards, first check for
  `kProjectFileName` (a regular file, or a symlink to one); if present,
  return `folder / kProjectFileName`. Otherwise, if the folder holds `.git`
  of any type (directory or file), return `std::nullopt`. Otherwise go to the
  parent, stopping after the filesystem root (`parent_path() == folder`).
  Don't throw on permission errors: use the `std::error_code` overloads and
  treat an error as "not there". Test with `TempDir` trees: file in start;
  file two levels up; child and parent both hold one (child wins); file next
  to a `.git` directory found from a subfolder; file above a `.git`
  directory, and above a `.git` file, not found. The "up to the filesystem
  root" case can't be made hermetic (a stray `/tmp/notch.toml` would find
  it): cover it by checking the search ends with `nullopt` from a `TempDir`
  subfolder when no file exists, guarded with `GTEST_SKIP` if
  `temp_directory_path()` or one of its parents holds a `notch.toml`.
- **Verify:** `make build && ctest --test-dir build/debug -R '^DiscoveryTest\.'`
- [x] Done

### D. Loader

- **Needs:** A, B
- **Owns:** `src/notch/project_loader.cc`, `tests/project_loader_test.cc`
- **Brief:** Implement `loadProject(file)` with toml++, the only file that
  includes it.
  - `Project::file` is `std::filesystem::absolute(file).lexically_normal()`;
    `root` is its parent. Every diagnostic about the file's contents uses
    that absolute path as `Diagnostic::file`.
  - Read the file into a string yourself (binary mode) and pass it to
    `toml::parse(content, path)`. If it can't be opened, throw one diagnostic
    with an empty `file`, no position, and message
    `cannot read <file as passed>: <reason>`, where reason is
    `std::generic_category().message(errno)` or the `std::error_code`'s
    message (e.g. `No such file or directory`). A folder passed as `file` is
    unreadable too.
  - A `toml::parse_error` becomes one diagnostic at its `source().begin`
    with its `description()`.
  - Then check every rule in the spec's file-format and error-message tables
    and collect **all** problems before throwing. Positions: a key's own
    source position when the key is wrong (unknown key, bad name, bad env
    name); the value's when the value is wrong; the table's header for a
    missing required key. Wrong-type messages, one per offending key:
    `project must be a table`, `targets must be a table`,
    `<target name> must be a table` (for `targets.x = 1`),
    `name must be a string`, `version must be a string`,
    `description must be a string`, `command must be a string or an array of strings`,
    `cwd must be a string`, `env must be a table of strings`,
    `<env key> must be a string` (for `env = { A = 1 }`),
    `depends_on must be an array of strings`.
  - Command: a string, or a non-empty array of strings; an empty array, or
    any blank Step (`isBlankStep`), gives `command must not be empty`, once
    per offending value, at that value.
  - A Target whose name is invalid still counts as declared (so depending on
    it gives no extra "unknown target" error) and its keys are still checked.
  - `depends_on`: for each entry, in order: self → `target '<name>' cannot depend on itself`;
    seen before in this list → `depends_on lists '<name>' more than once`;
    not a declared Target → `depends_on names unknown target '<name>'`; each
    at that entry's position. Build the graph from the remaining edges and
    call `findDependencyCycles`; report each cycle as
    `dependency cycle: a -> b -> a` at the `depends_on` value of the cycle's
    first Target.
  - Throw `ProjectError` with everything found, or return the `Project`
    (`steps` from `command`, `cwd` from `normalizeCwd`, `env`, `depends_on`
    in file order).
  - Tests write files in a `TempDir` and cover every "Valid files" and
    "Invalid files" acceptance criterion at the `loadProject` level, checking
    message **and** line:column. Include the spec's broken example
    (three diagnostics, sorted) and a file with problems on lines 2, 5 and 9.
- **Verify:** `make build && ctest --test-dir build/debug -R '^ProjectLoaderTest\.'`
- [x] Done

### E. Project printer

- **Needs:** core
- **Owns:** `src/notch/project_printer.cc`, `tests/project_printer_test.cc`
- **Brief:** Implement `printProject` exactly as the spec's Command line
  section says, using `path.string()` for `root:` and `file:`. Tests build
  `Project` values by hand: the spec's example (expect its output
  byte-for-byte, with the test's own paths); no description (line left
  out); no Targets (`targets: none`, no blank-line-then-list); Targets of
  which none has a description (names only, no padding, no trailing space);
  mixed, where padding is to the longest name over **all** Targets.
- **Verify:** `make build && ctest --test-dir build/debug -R '^ProjectPrinterTest\.'`
- [x] Done

### F. Command line

- **Needs:** core
- **Owns:** `src/notch/cli.cc`, `tests/cli_test.cc`
- **Brief:** Extend `run` to the spec's Command line section.
  - Usage line becomes `Usage: notch [--help] [--version] [-f|--file <path>] <subcommand>`,
    and the usage text lists the `project` subcommand.
  - Parse global options left to right before the subcommand: `--help`/`-h`
    and `--version`/`-V` act at once and never load the Project;
    `--file`/`-f` takes the next argument as its path. `--file` with no path
    following, or given twice, is a usage error (exit 2,
    `notch: --file needs a path` / `notch: --file given more than once`,
    then usage on stderr).
  - `project` with any further argument is a usage error (exit 2). Unknown
    subcommands and options keep today's message.
  - Loading: with `--file`, call `loadProject(path as given)`. Otherwise call
    `findProjectFile(std::filesystem::current_path())`; on `nullopt` print
    `notch: no notch.toml found in <start> or its parents` to stderr and
    return `kExitProject`.
  - On `ProjectError`, print `formatDiagnostic(d)` for each diagnostic, one
    per line, to stderr, nothing to stdout, and return `kExitProject`. On
    success, `printProject` to stdout and return `kExitOk`.
  - Tests cover only what holds against the core stubs: every exit-2 case,
    `--help` and `--version` returning 0 in a folder (`ScopedCurrentPath` on
    a `TempDir`) that holds an invalid `notch.toml`, and the
    no-file-found message (the discovery stub returns `nullopt`). Loading
    end to end belongs to integration.
- **Verify:** `make build && ctest --test-dir build/debug -R '^CliTest\.'`
- [x] Done

## Integration

- **Wires:** nothing new to register; core already put every file in CMake.
  Integration owns `tests/project_command_test.cc` (`ProjectCommandTest`):
  end-to-end tests through `run`, with `TempDir` trees and
  `ScopedCurrentPath`, one test per acceptance criterion in "Discovery and
  `--file`" and "Valid files", plus a sample of "Invalid files" checking
  stdout is empty, stderr matches, and exit is 3. Afterwards: tick the spec's
  acceptance criteria, drop the "(planned, …)" notes in `GLOSSARY.md`, and
  run the built binary by hand on this repo with a copy of the spec's example
  file.
- **Verify:**
  - `make build && make test && make lint`
  - `ctest --test-dir build/debug -R '^ProjectCommandTest\.'`
  - `cd /tmp/x && cp <example> notch.toml && mkdir -p src && cd src && ../../path/to/build/debug/notch project`
    prints the spec's example output; `echo $?` gives 0.
  - `build/debug/notch --file missing.toml project; echo $?` prints
    `notch: cannot read missing.toml: …` and 3.
- [x] Done

## Deviations

- **Core:** `formatDiagnostic` and `ProjectError` tests live in a new
  `tests/project_test.cc` (`ProjectTest`), not in any task-owned file.
- **Core:** `TempDir` and `ScopedCurrentPath` are in `namespace notch`, not
  `notch::testing`, which would shadow GoogleTest's `::testing`.
- **Core:** the Verify grep `grep -r toml src/notch/*.h` always matches the
  spec's `"notch.toml"` constant; the check that holds is
  `grep -rE 'toml\+\+|toml::|<toml' src/notch/*.h` finding nothing.
- **F:** `notch project extra` prints
  `notch: project takes no arguments, got 'extra'`, then usage, exit 2; the
  spec names the exit code but no message.
- **F:** global options with no subcommand after them (`notch -f a.toml`)
  behave like a bare `notch`: usage on stdout, exit 0. The spec doesn't say.
- **Process:** agent worktrees live under `.claude/worktrees/`, which Nx
  scanned as duplicate `notch` projects; `.gitignore` now ignores
  `/.claude/worktrees/`. Task commits were cherry-picked onto the feature
  branch (one commit each) instead of merged.
- **D:** where the spec is silent, the loader decides:
  - a mixed-type `command` or `depends_on` array gives one wrong-type
    diagnostic at the array; `command = []` gives `command must not be empty`;
    `depends_on = []` is valid.
  - an invalid project name or version is reported at the value; an invalid
    Target or env name at the key (the opening quote of a quoted key); a
    missing key at the `[` of its table's header; `targets.x = 1` at the value.
  - Target names in messages are written raw, without quotes.
  - an env key can get both a bad-name diagnostic and `<key> must be a string`.
  - every key of `targets` counts as declared, even one whose value is not a
    table.
  - a repeated `depends_on` entry is reported at its second occurrence.
  - a folder passed as the file reads as `Is a directory`.
