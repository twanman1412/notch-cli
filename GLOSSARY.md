# Glossary

## Bump

The step from the current Version to the next one, at one of three levels:
major, minor or patch. Each Conventional Commit since the Version tag asks for a
level: a breaking change asks for major, `feat` for minor, and `fix` or `perf`
for patch. The Bump is the highest level asked for. When no commit asks for
one, there is nothing to release.

- **Avoid:** increment, release type
- **In code:** `Bump`, `bumpFor`, `nextVersion` in `src/notch/versioning.h`
- **See also:** [Conventional Commit](#conventional-commit), [Version](#version)

## Changelog

The `CHANGELOG.md` file at the Project root. It has one section per Version,
newest first, listing the Conventional Commits that went into it.

- **Avoid:** release notes, history
- **In code:** `changelogSection`, `insertChangelogSection` in `src/notch/versioning.h`
- **See also:** [Conventional Commit](#conventional-commit)

## Conventional Commit

A commit whose message follows Conventional Commits 1.0.0: a header
`<type>[(<scope>)][!]: <subject>`, then optional body and footers. A `!` or a
`BREAKING CHANGE:` footer marks a breaking change. Commits whose message
doesn't follow it are skipped when versioning.

- **Avoid:** semantic commit, CC
- **In code:** `ConventionalCommit`, `parseConventionalCommit` in `src/notch/versioning.h`
- **See also:** [Bump](#bump), [Changelog](#changelog)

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

## Release

A Version recorded in git: the commit that holds it carries its Version tag.
`notch version --release` makes one by committing the new Version and its
Changelog section, then tagging that commit. Pushing it, or publishing it on a
git host, is not part of a Release.

- **Avoid:** publish, deploy, GitHub release (a page on the git host made from a Release)
- **In code:** `VersionOptions::release`, `runVersion` in `src/notch/version_command.h`
- **See also:** [Bump](#bump), [Version](#version), [Version tag](#version-tag)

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

## Target arguments

The arguments after the first `--` in `notch run <target> -- <arg>...`. notch
appends them, unchanged, to the last Step of the named Target. Its Dependencies
don't get them.

- **Avoid:** extra args, passthrough, parameters
- **In code:** `appendArguments` in `src/notch/target_arguments.h`
- **See also:** [Step](#step), [Target](#target)

## Version

The Project's current release number, a SemVer 2.0.0 string such as `1.2.0` or
`1.0.0-rc.1`, written without a leading `v`. It is stored in the Project file,
and `notch version` rewrites it.

- **Avoid:** release (a [Release](#release) is a Version recorded in git), tag
- **In code:** `Project::version` in `src/notch/project.h`
- **See also:** [Bump](#bump), [Project file](#project-file), [Release](#release), [Version tag](#version-tag)

## Version tag

The git tag `v<Version>` that marks the commit a Version was released from,
such as `v1.2.0`. The Version tag of the current Version is where versioning
starts counting commits; without one, every commit counts.

- **Avoid:** release tag, baseline
- **In code:** `versionTag` in `src/notch/versioning.h`
- **See also:** [Release](#release), [Version](#version)
