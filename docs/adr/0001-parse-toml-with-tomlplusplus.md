# 0001. Parse the Project file with toml++

- **Status:** Accepted
- **Date:** 2026-12-14

## Context

The Project file, `notch.toml`, is TOML 1.0 ([spec 0001](../specs/0001-project-file.md)).
notch is C++20 and has no TOML parser of its own. The spec requires every
validation error to name `<file>:<line>:<column>`. So the parser must report
the source position of every key and value, not only of syntax errors.
Whatever parser we pick sits under every subcommand that loads a Project, so
replacing it later means reworking the loader and its error reporting.

## Decision

We parse the Project file with [toml++](https://github.com/marzer/tomlplusplus)
(MIT). CMake pulls it in through `FetchContent` from a release archive pinned
by URL and SHA256, the same way googletest comes in. toml++ stays behind
notch's own loader: no toml++ type appears in a public notch header.

## Alternatives

- **toml11**: its rustc-style error messages and file-order tables are good.
  It lost because its heavier template API costs compile time, and toml++
  already gives the node positions we need.
- **A hand-written parser**: it would need no dependency. It lost because
  full TOML 1.0 (inline tables, multi-line and literal strings, dates, dotted
  keys) is a lot of work to get right, and parsing isn't where notch adds value.

## Consequences

- notch has its first third-party dependency outside the tests. A
  configure step now fetches it, so offline builds need a populated
  FetchContent cache.
- toml++ returns tables sorted by key, not in file order. notch sorts Targets
  by name anyway, so nothing depends on file order.
- Since toml++ is hidden behind the loader, a later switch of parser only
  touches the loader's implementation file.
