# 0006. Pass arguments to a Target

- **Status:** Implemented
- **Date:** 2026-12-24

## Problem

A Target always runs exactly the Steps written in `notch.toml`. A developer who
wants to try a fresh build of notch types two commands, `notch run build` and
then `./build/debug/notch --version`. A Target could build and start it, but
only with fixed arguments: `notch run dev -- --version` is refused with
`run takes only target names, got '--'`.

This hurts anyone whose Target wraps a program that takes options: a test
runner with a filter, a dev server with a port, or the executable being built.
They fall back to typing the raw command, and lose the Target's Dependencies,
`cwd` and `env`.

## Behaviour

`notch run <target> -- <arg>...` runs the Target and its Dependencies as
[spec 0002](0002-run-targets.md) describes, and appends the
**Target arguments**, everything after the first `--`, to the Target's last
Step. With this Target:

```toml
[targets.dev]
description = "Build notch and run it"
command = "./build/debug/notch"
depends_on = ["build"]
```

```
$ notch run dev -- --version
> build: ...
...
> dev: ./build/debug/notch --version
notch 0.0.1
```

The program receives each argument unchanged. Spaces, quotes, `$` and `*` have
no special meaning to the Shell, so no second layer of quoting is needed:

```
$ notch run test -- -R 'Run order|a $HOME'
...
> test: ctest --test-dir build/debug --build-config Debug --output-on-failure -R 'Run order|a $HOME'
```

Dependencies and the Target's earlier Steps never get the arguments. Without
arguments, `notch run` behaves as before.

Target arguments need exactly one named Target:

```
$ notch run lint test -- --verbose
notch: arguments after '--' need exactly one target, got 2
```

## Out of scope

- The short form `notch dev`. Spec 0002's decision stands: Targets run only
  through `notch run`.
- Placeholders that put the arguments elsewhere in a Step, and a way for a
  Target to refuse or describe its arguments.
- Arguments for several Targets, or for Dependencies.
- Passing on the program's own exit code. A failing Step still exits 1.
- Running the program in the folder notch was started in. It runs in the
  Target's `cwd`, so relative paths in arguments are taken from there.
- A `dev` Target for Visual Studio builds, which put the executable in
  `build/debug/Debug/`.

## Contract

### Command line

```
  run <target>... [-- <arg>...]
                      run targets and their dependencies;
                      arguments after -- go to the target's last step
```

- The first `--` after `run` ends the Target names. Everything after it is a
  Target argument, including a second `--`, options such as `--help`, and empty
  arguments.
- `--` with nothing after it is the same as no `--`, for any number of Targets.
- The checks run in this order, and the first that fails stops notch before
  anything runs:

| # | Check | Message on stderr | Exit |
|---|-------|-------------------|------|
| 1 | a Target is named | `notch: run needs at least one target`, then usage | 2 |
| 2 | no name before `--` starts with `-` | `notch: run takes only target names before '--', got '<arg>'`, then usage | 2 |
| 3 | with arguments, exactly one name is given | `notch: arguments after '--' need exactly one target, got <n>`, then usage | 2 |
| 4 | the Project loads | as in spec 0001 | 3 |
| 5 | the names are Targets | `notch: unknown target '<name>'` | 2 |
| 6 | a Shell is found | as in spec 0002 | 1 |
| 7 | the Shell can pass every argument (`cmd.exe` only) | `notch: cmd.exe cannot pass the argument '<arg>': it contains '"', '%' or a line break`, for the first such argument | 2 |

`<n>` counts names as typed, so `dev dev` is 2.

### The Step that runs

The last Step without its trailing whitespace, then for each argument a space
and the argument, quoted when needed. The echo shows this same text.

| Shell | Left bare when not empty and made only of | Otherwise |
|-------|-------------------------------------------|-----------|
| `sh` | ASCII letters, digits and `_ - . / : = , @ % +` | in single quotes, each `'` written as `'\''` |
| `cmd.exe` | ASCII letters, digits and `_ - . / : @ + \` | in double quotes, backslashes before the closing quote doubled |

### C++ interface

`src/notch/target_arguments.h` (new, internal):

```cpp
// Whether a Shell of this kind can pass argument on unchanged. Always true
// for kSh; false for kCmd when it holds '"', '%', CR or LF.
bool canPassArgument(ShellKind kind, std::string_view argument);

// step without trailing whitespace, followed by each of args, quoted for a
// Shell of this kind. Returns step unchanged when args is empty. Every
// argument must satisfy canPassArgument.
std::string appendArguments(ShellKind kind, std::string_view step, std::span<const std::string> args);
```

`src/notch/runner.h`: `runTargets` gains `std::span<const std::string> args`
after `targets`. When `args` isn't empty, `targets` holds exactly one name, and
that Target's last Step runs with them. `runStep` doesn't change.

`notch.toml` gets no new key. This repository's own gains the `dev` Target
above, and `AGENTS.md` and `README.md` describe it.

## Decisions

- **Append to the last Step.** Existing Targets take arguments without being
  changed, and a released notch can still load a Project file written with this
  in mind. A placeholder is more precise, but every Target would have to opt in.
- **Exactly one Target.** Guessing which of several Targets the arguments are
  for is easy to misread. This can be relaxed later without breaking anyone.
- **Only after `--`.** `notch run dev --version` stays an error, so an option
  notch gains later can't change what a Target receives. The message now
  mentions `--`.
- **Quoted text, not `"$@"`.** The echo then shows exactly what runs, and it
  works the same way for both Shells.
- **Refuse what `cmd.exe` can't quote.** It expands `%NAME%` even inside quotes,
  and a `"` ends its quoting. Refusing is better than passing on something else,
  or running part of an argument as a command.
- **Assumption:** the arguments go after the Step's text, whatever that is. After
  a pipe they reach the last program, and after a trailing `# comment` they are
  lost. The author can move the program to a last Step of its own.
- **Known limitation: `sh.exe` on Windows.** Git for Windows and MSYS2 may rewrite
  arguments that look like Unix paths, such as `/foo`, when starting a native
  program. Steps written in `notch.toml` have the same problem.
- **Known limitation: non-ASCII arguments on Windows.** notch reads its command
  line in the system code page but starts Steps from UTF-8, so unless that code
  page is UTF-8, the Step usually fails with `invalid UTF-8`.
- **Known limitation: a Step that ends in a backslash.** `sh` reads the backslash
  and the space notch adds as an escaped space, so the first argument arrives with
  a space in front. Such a Step is almost always a mistake, so notch doesn't check
  for it.
- **Bootstrapping.** The installed notch passes arguments only once a release has
  this feature. Until then, use `./build/debug/notch run dev -- <arg>...`.
- **Trailing whitespace** is spaces, tabs, line feeds, carriage returns, vertical
  tabs and form feeds, the same set that makes a Step blank in spec 0001.
- **One message for check 2.** It mentions `--` even when the command line has
  none, since that is how to pass an option on.
- **Check 7 prints the argument as it is**, line breaks included, and no usage: the
  command line is well formed, but this Shell can't pass it on.

## Acceptance criteria

Passing arguments (with a program that prints each argument it receives):

- [x] `notch run dev -- --version` in this repository runs `build`, then prints
      the built notch's Version, and exits 0.
- [x] One argument and several arguments arrive in order.
- [x] These arrive unchanged through `sh`: an empty argument, `a b`, `it's`, `"`,
      `$HOME`, `*`, `;`, `\`, a line break, `--help` and a second `--`.
- [x] In a Target with two Steps and a Dependency, only the last Step gets them.
- [x] A Step that ends in a line break gets the arguments on its own line.
- [x] The echo shows the Step with its arguments: `x --a=1` bare, `a b` as `'a b'`,
      `it's` as `'it'\''s'`, and an empty one as `''`.
- [x] A last Step that fails with arguments exits 1 with spec 0002's failure line.

Command line:

- [x] `run dev --` and `run a b --` behave exactly as without `--`.
- [x] `run`, `run --` and `run -- x` exit 2 with `run needs at least one target`.
- [x] `run a b -- x` and `run a a -- x` exit 2 with `got 2` and run nothing, even
      where there is no Project file.
- [x] `run dev --version` exits 2 with check 2's message.
- [x] `run nope -- x` exits 2 with `unknown target 'nope'`.
- [x] `notch --help` shows the new `run` usage.

`cmd.exe`:

- [x] `a b`, `a&b`, `C:\my dir\` and an empty argument arrive unchanged.
- [x] An argument with `"`, `%`, CR or LF exits 2 with check 7's message, and
      nothing runs, not even a Dependency.
