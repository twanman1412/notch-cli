# Specs

| Spec | Status | Summary |
|------|--------|---------|
| [0001 Project file](0001-project-file.md) | Implemented | Lets a developer declare a project's name, version and targets in `notch.toml`, which notch finds, validates and prints with `notch project`. |
| [0002 Run Targets](0002-run-targets.md) | Implemented | Lets a developer run any Target and its Dependencies with `notch run <target>...`, stopping at the first failing Step. |
| [0003 Version from Conventional Commits](0003-version-from-conventional-commits.md) | Implemented | Lets a developer bump the Version in `notch.toml` and update `CHANGELOG.md` from the Conventional Commits since the last Version tag, with `notch version`. |
| [0004 Release with `notch version --release`](0004-release-with-notch-version.md) | Implemented | Lets a developer bump the Version, commit it and create its Version tag in one step, with `notch version --release`. |
| [0005 Self-hosting](0005-self-hosting.md) | Implemented | Lets contributors and CI build, test and release notch with notch itself, without Nx or Node. |
| [0006 Pass arguments to a Target](0006-pass-arguments-to-a-target.md) | Implemented | Lets a developer pass arguments to the program a Target runs, with `notch run <target> -- <arg>...`. |
