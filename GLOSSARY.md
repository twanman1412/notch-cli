# Glossary

## Dependency

A Target that must run before another Target. A Target lists its Dependencies by
name in `depends_on`.

- **Avoid:** prerequisite, requirement
- **In code:** `Target::depends_on` in `src/notch/project.h`
- **See also:** [Target](#target)

## Discovery

How notch finds the Project file when none is named. It searches the folder
notch was started in, then each parent folder. The search stops at the first
folder that holds a `notch.toml`, or at a git repository's root (a folder that
holds `.git`), or at the filesystem root.

- **Avoid:** lookup, resolution
- **In code:** `findProjectFile` in `src/notch/project.h`
- **See also:** [Project file](#project-file), [Project root](#project-root)

## Project

A codebase that notch manages. It has a name, a Version, and a set of Targets,
all declared in its Project file.

- **Avoid:** workspace, repo (a git repository can hold a Project but is not one)
- **In code:** `Project` in `src/notch/project.h`
- **See also:** [Project file](#project-file), [Target](#target)

## Project file

The `notch.toml` file that declares a Project: its `[project]` table and its
`[targets.<name>]` tables.

- **Avoid:** config, manifest, metadata file
- **In code:** `kProjectFileName`, `loadProject` in `src/notch/project.h`
- **See also:** [Discovery](#discovery), [Project](#project)

## Project root

The folder that holds the Project file. A Target's `cwd` is relative to the
Project root.

- **Avoid:** base dir, workspace root
- **In code:** `Project::root` in `src/notch/project.h`
- **See also:** [Project file](#project-file)

## Run order

The sequence of Targets that one `notch run` runs. Each named Target comes
after its Dependencies, which come depth-first in `depends_on` order. The named
Targets come in the order given on the command line, and every Target appears
at most once.

- **Avoid:** schedule, plan (a plan is a build document), pipeline
- **In code:** `runOrder` in `src/notch/runner.h`
- **See also:** [Dependency](#dependency), [Target](#target)

## Shell

The program that runs each Step: `/bin/sh -c <step>` on Unix. On Windows it is
`sh.exe -c <step>` when `sh.exe` is on the `PATH`, and `cmd.exe /d /s /c` otherwise.

- **Avoid:** interpreter, terminal
- **In code:** `Shell`, `findShell` in `src/notch/process.h`
- **See also:** [Step](#step)

## Step

One shell command line that a Target runs. A Target's `command` key holds one
Step, as a string, or several Steps, as an array, which run in order.

- **Avoid:** command (it is the TOML key, but in prose it gets confused with
  Subcommand), action, script
- **In code:** `Target::steps` in `src/notch/project.h`
- **See also:** [Target](#target)

## Subcommand

A verb on notch's own command line, such as `notch project`.

- **Avoid:** command, verb
- **In code:** `run` in [`src/notch/cli.cc`](src/notch/cli.cc) dispatches on it
- **See also:** [Step](#step)

## Target

A named task that a Project defines, such as `build`, `test` or `test:unit`.
It runs one or more Steps, and it can have a description, a working folder,
environment variables and Dependencies.

- **Avoid:** task, script, job
- **In code:** `Target` in `src/notch/project.h`
- **See also:** [Dependency](#dependency), [Step](#step)

## Version

The Project's current release number, a SemVer 2.0.0 string such as `1.2.0` or
`1.0.0-rc.1`, written without a leading `v`. It is stored in the Project file,
and notch's release feature rewrites it.

- **Avoid:** release (a Release is a published Version, defined in a later spec), tag
- **In code:** `Project::version` in `src/notch/project.h`
- **See also:** [Project file](#project-file)
