# 0001. Project file

- **Status:** Implemented
- **Date:** 2026-12-14

## Problem

notch has no idea what a Project is. Before it can run Targets or version
releases, it needs a description of the Project it works on. Right now a
developer who moves between a CMake repo, a Node repo and a Python repo has to
remember different commands and conventions in each. There is nowhere to write
down once, in a form that doesn't depend on the language, what the Project is
called, what Version it's at, and what Targets it has.

This hurts two groups. Developers need a file they can write by hand and read
at a glance. notch's later features, the Target runner and release versioning,
need one validated, in-memory model of the Project to build on.

## Behaviour

A developer declares their Project in a **Project file**, `notch.toml`, at the
**Project root**:

```toml
[project]
name = "notch"
version = "0.1.0"
description = "Project-agnostic project manager"

[targets.build]
description = "Debug build, warnings as errors"
command = [
    "cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug",
    "cmake --build build/debug",
]

[targets.test]
description = "Run every test"
command = "ctest --test-dir build/debug --output-on-failure"
depends_on = ["build"]

[targets."test:unit"]
command = "ctest --test-dir build/debug -L unit"
cwd = "tests"
env = { GTEST_COLOR = "yes" }
depends_on = ["build"]
```

**Discovery.** Any subcommand that needs the Project searches the folder notch
was started in, then each parent folder in turn. The first folder that holds a
`notch.toml` wins, and that folder is the Project root. The search stops,
without a match, after a folder that holds `.git` (a directory or a file,
which covers worktrees and submodules), because that is the root of a git
repository. Outside any repository it stops after the filesystem root. Each
folder is checked for `notch.toml` before its `.git`, so a Project file at
the repository root is found.

**Override.** The global option `--file <path>` (or `-f <path>`), written
before the subcommand, loads exactly that file and skips Discovery. A relative
path is taken from the folder notch was started in. The file's folder is the
Project root.

**Validation.** notch loads the whole file or nothing. If it can't parse the
TOML, it reports the first syntax error. If the TOML parses, it checks every
rule below and reports **all** the problems it finds, one per line on stderr,
in the form `<file>:<line>:<column>: <message>`, sorted by line and then
column. A problem with no position in the file is printed as `<file>: <message>`.
Any Project file problem, including no file found, exits with code 3.

**Inspection.** `notch project` loads the Project and prints what notch
understood. It exits 0 when the file is valid, so it also works as a check:

```
$ cd notch/src && notch project
name: notch
version: 0.1.0
description: Project-agnostic project manager
root: /home/dev/notch
file: /home/dev/notch/notch.toml

targets:
  build      Debug build, warnings as errors
  test       Run every test
  test:unit
```

A broken file:

```
$ notch project
/home/dev/notch/notch.toml:6:1: [targets.build] is missing required key 'command'
/home/dev/notch/notch.toml:7:1: unknown key 'comand' in [targets.build]
/home/dev/notch/notch.toml:12:15: depends_on names unknown target 'bulid'
$ echo $?
3
```

## Out of scope

- Running Targets, ordering their Dependencies at run time, and how Steps are
  run (which shell, failure handling). The Target runner spec covers these.
  This spec only parses and validates `depends_on`, `cwd` and `env`.
- Bumping or writing the Version, and anything else to do with releases.
- Several Projects in one repository, nested Projects, workspaces, and
  including or inheriting from other files.
- Expanding variables in `env`, `cwd` or Steps (`$HOME`, `${VAR}`).
- Checking at load time that a Target's `cwd` folder exists. It may be made by
  an earlier Target.
- JSON or other machine-readable output from `notch project`.
- A schema version key, a `notch init` subcommand, and Steps that differ per
  operating system.

## Contract

### File format: `notch.toml`

The file is TOML 1.0, encoded as UTF-8. A key or table not listed here is an
error.

| Key                         | Type                         | Required | Rule                                                                                       |
|-----------------------------|------------------------------|----------|--------------------------------------------------------------------------------------------|
| `project`                   | table                        | yes      |                                                                                            |
| `project.name`              | string                       | yes      | matches `^[a-z0-9][a-z0-9_-]*$`                                                            |
| `project.version`           | string                       | yes      | a SemVer 2.0.0 version (`MAJOR.MINOR.PATCH[-PRERELEASE][+BUILD]`), no leading `v`          |
| `project.description`       | string                       | no       | any text                                                                                   |
| `targets`                   | table of tables              | no       | each key is a Target name matching `^[a-z0-9][a-z0-9_:-]*$`; a name with `:` must be quoted in TOML |
| `targets.<name>.command`    | string, or array of strings  | yes      | one Step, or one or more Steps run in order; every Step contains a non-whitespace character; an array is not empty |
| `targets.<name>.description`| string                       | no       | any text                                                                                   |
| `targets.<name>.cwd`        | string                       | no       | a relative path that, normalized, stays inside the Project root; defaults to the Project root |
| `targets.<name>.env`        | table of strings             | no       | every key matches `^[A-Za-z_][A-Za-z0-9_]*$`; every value is a string                      |
| `targets.<name>.depends_on` | array of strings             | no       | every entry names another Target in the file; no duplicates; no Dependency cycles          |

Names and environment variable keys are case-sensitive.

### Error messages

Each problem is one diagnostic. Its position is that of the offending key, or
of the value when the value is what's wrong. A missing required key takes the
position of its table's header.

| Problem                         | Message                                                        |
|---------------------------------|----------------------------------------------------------------|
| TOML syntax error               | the parser's description of the error                          |
| unknown key                     | `unknown key '<key>' in <table>` (`<table>` is `the top level`, `[project]` or `[targets.<name>]`) |
| missing `[project]`             | `missing required table [project]` (no position)               |
| missing required key            | `<table> is missing required key '<key>'`                      |
| wrong type                      | `<key> must be <expected type>`, e.g. `version must be a string` |
| bad project name                | `invalid project name '<name>': use lowercase letters, digits, '-' and '_', starting with a letter or digit` |
| bad Target name                 | `invalid target name '<name>': use lowercase letters, digits, '-', '_' and ':', starting with a letter or digit` |
| bad Version                     | `invalid version '<value>': expected a SemVer version such as 1.2.0` |
| empty Step                      | `command must not be empty`                                    |
| bad `cwd`                       | `cwd must be a relative path inside the project root`          |
| bad env key                     | `invalid environment variable name '<key>'`                    |
| unknown Dependency              | `depends_on names unknown target '<name>'`                     |
| self or duplicate Dependency    | `target '<name>' cannot depend on itself` / `depends_on lists '<name>' more than once` |
| Dependency cycle                | `dependency cycle: a -> b -> a`, reported once per cycle at the `depends_on` value of the cycle's alphabetically first Target, and starting with it (see Decisions) |
| no Project file found           | `notch: no notch.toml found in <start> or its parents` (exit 3) |
| `--file` path missing or unreadable | `notch: cannot read <path>: <reason>` (exit 3)             |

### C++ interface: `src/notch/project.h`

```cpp
namespace notch {

// The file name Discovery looks for.
constexpr std::string_view kProjectFileName = "notch.toml";

struct Target {
    std::string name;
    std::string description;                         // empty when absent
    std::vector<std::string> steps;                  // at least one; `command` as a string becomes one Step
    std::filesystem::path cwd;                       // relative to the Project root, normalized; empty means the root
    std::map<std::string, std::string> env;          // empty when absent
    std::vector<std::string> depends_on;             // in file order; every entry names a Target
};

struct Project {
    std::filesystem::path file;                      // absolute, normalized path of the Project file
    std::filesystem::path root;                      // file.parent_path()
    std::string name;
    std::string version;                             // validated SemVer string, as written
    std::string description;                         // empty when absent
    std::map<std::string, Target> targets;           // keyed and sorted by name
};

// One problem in a Project file. line and column count from 1; both are 0
// when the problem has no position in the file. file is empty when the
// problem isn't about the file's contents (it cannot be read).
struct Diagnostic {
    std::filesystem::path file;
    int line;
    int column;
    std::string message;
};

// Thrown by loadProject. what() is the first diagnostic's text.
class ProjectError : public std::runtime_error {
public:
    explicit ProjectError(std::vector<Diagnostic> diagnostics);

    // Every problem found, sorted by line, then column. Never empty.
    const std::vector<Diagnostic> &diagnostics() const;
};

// Formats a diagnostic as one line, without a newline:
// "<file>:<line>:<column>: <message>" when it has a position,
// "<file>: <message>" when line is 0, and "notch: <message>" when file is empty.
std::string formatDiagnostic(const Diagnostic &diagnostic);

// Discovery: searches start, then each parent folder, for kProjectFileName,
// stopping after a folder that holds .git or after the filesystem root.
// start must be absolute. Returns the absolute path of the file, or
// std::nullopt when there isn't one.
std::optional<std::filesystem::path> findProjectFile(const std::filesystem::path &start);

// Reads, parses and validates the Project file at file. Throws ProjectError
// listing every problem when the file cannot be read, does not parse, or
// breaks a rule of this spec.
Project loadProject(const std::filesystem::path &file);

}  // namespace notch
```

No toml++ type appears in this header ([ADR 0001](../adr/0001-parse-toml-with-tomlplusplus.md)).

### Command line

```
Usage: notch [--help] [--version] [-f|--file <path>] <subcommand>
```

- `kExitProject = 3` joins `kExitOk = 0` and `kExitUsage = 2` in `src/notch/cli.h`.
- `--file`/`-f` comes before the subcommand. Giving it without a path, or
  more than once, is a usage error (exit 2).
- `--help` and `--version` never load the Project.
- `notch project` takes no arguments; an extra argument is a usage error (exit 2).
- `notch project` prints these lines to stdout, in order: `name: <name>`,
  `version: <version>`, `description: <description>` (left out when the
  description is empty), `root: <root>`, `file: <file>`, a blank line, then
  `targets:`. Each Target follows on its own line, in name order: two spaces,
  then the name. When the Target has a description, the name is padded with
  spaces to the length of the longest Target name, and two spaces and the
  description follow. A line never ends in a space. With no Targets, the
  header line is `targets: none`.
- When loading fails, `notch project` prints nothing on stdout, prints the
  diagnostics on stderr, and exits 3.

## Decisions

- **TOML, named `notch.toml`.** It is short, easy to read, and has comments,
  unlike JSON. It also has none of YAML's surprises with implicit typing.
- **Discovery stops at the git repository root.** A Project file outside the
  repository, such as one in a home folder, never gets picked up by accident.
  Outside any repository the search goes on to the filesystem root, so notch
  also works in a plain folder.
- **The Version lives in the Project file.** That gives one place to look,
  and it can be read without git. The release feature rewrites it. Tags record
  Versions; they don't define them.
- **Strict about unknown keys.** A typo like `comand` fails at once instead of
  being silently ignored. The cost: a file that uses keys from a newer notch
  fails on an older one.
- **Strict names.** Project and Target names are lowercase ASCII, so they're
  safe on the command line, in file names and in tags. `:` is allowed in
  Target names for groups such as `test:unit`.
- **`command` is a string or an array.** A one-step Target stays a one-liner,
  and a multi-step Target needs no `&&` chain. The domain calls each entry a
  Step, so that "command" is left to mean the TOML key (see
  [GLOSSARY.md](../../GLOSSARY.md#step)).
- **`env` values must be strings.** That avoids guessing how to format
  numbers, booleans or dates as environment variable values.
- **Report all validation errors at once**, compiler style, so a broken file
  gets fixed in one pass. A syntax error stops at the first one, because the
  parser can't recover. Every Project file problem shares exit code 3, so a
  script can tell it apart from a usage error.
- **Parse with toml++**, hidden behind `loadProject`
  ([ADR 0001](../adr/0001-parse-toml-with-tomlplusplus.md)).
- **One cycle per first Target.** Listing every cycle can grow exponentially,
  so for each Target, alphabetically, notch reports at most one cycle that
  starts and ends at it and passes only through Targets after it, following
  `depends_on` in file order. Overlapping cycles are each reported in one
  pass (`a -> b -> a` and `b -> c -> b`); two cycles through the same first
  Target are reported once.
- **Where diagnostics point.** A bad project name or Version is reported at
  its value; a bad Target or env name at its key; a missing key at the `[` of
  its table's header; a Dependency cycle at the `depends_on` value; a repeated
  `depends_on` entry at its second occurrence. Names in messages are written
  raw, without quotes.
- **Mixed-type arrays.** A `command` or `depends_on` array holding anything
  but strings gives one wrong-type diagnostic at the array. `command = []` is
  an empty command; `depends_on = []` is valid. An env key can get both a
  bad-name and a wrong-type diagnostic. Every key of `targets` counts as
  declared, even when its value isn't a table.
- **An empty `cwd` is the Project root**, like `"."`.
- **Command-line edges.** `notch project extra` prints
  `notch: project takes no arguments, got 'extra'`, then usage, and exits 2.
  Global options with no subcommand (`notch -f a.toml`) act like a bare
  `notch`: usage on stdout, exit 0. A folder given to `--file` cannot be read
  (`Is a directory`).
- **Assumption:** the folder notch starts in is taken as the OS reports it
  (`std::filesystem::current_path()`). Symlinks are not resolved beyond that.

## Acceptance criteria

Discovery and `--file`:

- [x] Started in a folder that holds a valid `notch.toml`, `notch project` exits 0 and prints `root: <that folder>`.
- [x] Started two folders below a folder holding `notch.toml`, with no `.git` in between, `notch project` finds that file.
- [x] When both a folder and its parent hold a `notch.toml`, starting in the child folder loads the child's file.
- [x] A `notch.toml` in the same folder as `.git` is found when starting in a subfolder.
- [x] A `notch.toml` above a folder holding `.git` (a directory, or a file) is not found from inside that repository: the result is `notch: no notch.toml found in <start> or its parents`, exit 3.
- [x] Outside any git repository, with no `notch.toml` up to the filesystem root, the result is the same error and exit 3.
- [x] `notch --file other/notch.toml project` and `notch -f other/notch.toml project` load that file even when the current folder holds a different `notch.toml`, and print its absolute path as `file:` and its folder as `root:`.
- [x] `notch --file missing.toml project` prints `notch: cannot read missing.toml: …` and exits 3.
- [x] `notch --file` with no path, and `notch -f a.toml -f b.toml project`, exit 2.
- [x] `notch --version` and `notch --help` exit 0 even when the current folder holds an invalid `notch.toml`.

Valid files:

- [x] The example file in **Behaviour** loads. `notch project` prints exactly the output shown there, with its own root and file paths, and exits 0.
- [x] A file holding only `[project]` with `name` and `version` loads, with zero Targets. `notch project` prints `targets: none` and leaves out the description line.
- [x] `command = "make"` loads as a Target with one Step, `make`. `command = ["a", "b"]` loads as two Steps, `a` then `b`.
- [x] `cwd = "tests/../src"` loads as `src`. `cwd = "."` loads as the Project root (empty `cwd`).
- [x] Versions `0.0.0`, `1.2.3`, `1.0.0-rc.1` and `1.0.0+build.5` are accepted.
- [x] The Target names `a`, `0`, `test:unit` and `build_debug-2` are accepted.
- [x] `notch project` lists Targets in name order whatever order the file declares them in. A Target without a description is printed as its name alone, with no trailing spaces.

Invalid files: each one exits 3, prints nothing on stdout, and prints the listed message on stderr with the position of the offending key or value:

- [x] A TOML syntax error, such as `name = ` with no value, prints one diagnostic, with the line and column of the error.
- [x] A file with no `[project]` table prints `<file>: missing required table [project]`.
- [x] `[project]` without `name`, or without `version`, prints `[project] is missing required key '<key>'`.
- [x] A Target without `command` prints `[targets.<name>] is missing required key 'command'`.
- [x] An unknown key at the top level, in `[project]` or in a Target, prints `unknown key '<key>' in <table>`.
- [x] `version = 1` prints `version must be a string`. `depends_on = "build"` prints `depends_on must be an array of strings`. `env = { A = 1 }` prints a wrong-type message for `A`.
- [x] Project names `Notch`, `-notch`, `my notch` and `""` are each rejected with the invalid project name message.
- [x] Target names `Build`, `:test`, `-x` and `a.b` are each rejected with the invalid target name message.
- [x] Versions `v1.0.0`, `1.0`, `01.0.0` and `1.0.0-` are each rejected with the invalid version message.
- [x] `command = ""`, `command = "   "`, `command = []` and `command = ["ok", ""]` are each rejected.
- [x] `cwd = "/abs"`, `cwd = ".."` and `cwd = "a/../../b"` are each rejected. `cwd = "build"` is accepted although no `build` folder exists.
- [x] `env = { "1X" = "a" }` and `env = { "A-B" = "a" }` are rejected; `env = { _A1 = "a" }` is accepted.
- [x] `depends_on = ["nope"]`, a Target depending on itself, and `depends_on = ["a", "a"]` are each rejected with their own messages.
- [x] With `a -> b -> a`, exactly one diagnostic, `dependency cycle: a -> b -> a`, appears, at `a`'s `depends_on`. A three-Target cycle is reported once.
- [x] A file with three independent problems on lines 2, 5 and 9 prints three diagnostics in line order, and only those.
- [x] `notch project extra` exits 2.
