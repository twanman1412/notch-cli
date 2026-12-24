#include "notch/cli.h"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <optional>
#include <ostream>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "notch/files.h"
#include "notch/process.h"
#include "notch/project.h"
#include "notch/project_printer.h"
#include "notch/runner.h"
#include "notch/target_arguments.h"
#include "notch/version.h"
#include "notch/version_command.h"

namespace notch {
namespace {

constexpr std::string_view kUsage =
        "Usage: notch [--help] [--version] [-f|--file <path>] <subcommand>\n"
        "\n"
        "Project-agnostic project manager: run targets and version from Conventional Commits.\n"
        "\n"
        "Options:\n"
        "  -h, --help          print this help and exit\n"
        "  -V, --version       print the version and exit\n"
        "  -f, --file <path>   load this Project file instead of searching for notch.toml\n"
        "\n"
        "Subcommands:\n"
        "  project             print the Project as notch understands it\n"
        "  run <target>... [-- <arg>...]\n"
        "                      run targets and their dependencies;\n"
        "                      arguments after -- go to the target's last step\n"
        "  version [--dry-run] [--release]\n"
        "                      bump the Version from Conventional Commits;\n"
        "                      --release also commits and tags it\n";

int usageError(std::string_view message, std::ostream &err) {
    err << "notch: " << message << "\n\n"
        << kUsage;
    return kExitUsage;
}

int unknownArgument(std::string_view argument, std::ostream &err) {
    err << "notch: unknown option or command '" << argument << "'\n\n"
        << kUsage;
    return kExitUsage;
}

// Loads the Project from file, or by Discovery from the current folder when
// file is std::nullopt. On failure, prints the not-found error or the
// Project file's diagnostics to err and returns std::nullopt.
std::optional<Project> loadProjectFor(const std::optional<std::filesystem::path> &file, std::ostream &err) {
    std::filesystem::path project_file;
    if (file) {
        project_file = *file;
    } else {
        const std::filesystem::path start = std::filesystem::current_path();
        const std::optional<std::filesystem::path> found = findProjectFile(start);
        if (!found) {
            err << "notch: no notch.toml found in " << start.string() << " or its parents\n";
            return std::nullopt;
        }

        project_file = *found;
    }

    try {
        return loadProject(project_file);
    } catch (const ProjectError &error) {
        for (const Diagnostic &diagnostic : error.diagnostics()) {
            err << formatDiagnostic(diagnostic) << '\n';
        }
        return std::nullopt;
    }
}

// Runs `notch project`: loads the Project and prints it.
int runProject(const std::optional<std::filesystem::path> &file, std::ostream &out, std::ostream &err) {
    const std::optional<Project> project = loadProjectFor(file, err);
    if (!project) return kExitProject;

    printProject(*project, out);
    return kExitOk;
}

// The Shell for this run, or nullopt after writing why it can't be found to
// err.
std::optional<Shell> shellFor(std::ostream &err) {
    try {
        return findShell();
    } catch (const std::exception &error) {
        err << "notch: " << error.what() << '\n';
        return std::nullopt;
    }
}

// Runs `notch run <target>... [-- <arg>...]`: splits args at the first `--`
// into names and Target arguments, checks them, loads the Project, checks the
// names against its Targets and the arguments against the Shell, then runs the
// Targets and their Dependencies.
int runRun(const std::optional<std::filesystem::path> &file, std::span<const std::string_view> args,
           std::ostream &out, std::ostream &err) {
    const auto separator = std::ranges::find(args, "--");
    const std::span<const std::string_view> names(args.begin(), separator);
    const std::vector<std::string> target_args(separator == args.end() ? separator : separator + 1, args.end());

    if (names.empty()) return usageError("run needs at least one target", err);

    for (const std::string_view name : names) {
        if (name.starts_with('-')) return usageError("run takes only target names before '--', got '" + std::string(name) + "'", err);
    }

    if (!target_args.empty() && names.size() != 1) {
        return usageError("arguments after '--' need exactly one target, got " + std::to_string(names.size()), err);
    }

    const std::optional<Project> project = loadProjectFor(file, err);
    if (!project) return kExitProject;

    std::unordered_set<std::string_view> reported;
    for (const std::string_view name : names) {
        if (project->targets.contains(std::string(name))) continue;
        if (!reported.insert(name).second) continue;

        err << "notch: unknown target '" << name << "'\n";
    }

    if (!reported.empty()) return kExitUsage;

    const std::vector<std::string> targets(names.begin(), names.end());

    const std::optional<Shell> shell = shellFor(err);
    if (!shell) return kExitTargetFailed;

    for (const std::string &arg : target_args) {
        if (canPassArgument(shell->kind, arg)) continue;

        err << "notch: cmd.exe cannot pass the argument '" << arg << "': it contains '\"', '%' or a line break\n";
        return kExitUsage;
    }

    // Nothing of notch's own may interleave with the Steps' output.
    out.flush();
    return runTargets(*project, targets, target_args, *shell, err);
}

// Today's date for the Changelog, or nullopt after writing why it can't be
// read to err.
std::optional<std::string> dateFor(std::ostream &err) {
    try {
        return localDate();
    } catch (const std::exception &error) {
        err << "notch: " << error.what() << '\n';
        return std::nullopt;
    }
}

// Runs `notch version [--dry-run] [--release]`: checks args, loads the
// Project, then works out the next Version and writes it with its Changelog
// section. With --release, also commits and tags them.
int runVersionSubcommand(const std::optional<std::filesystem::path> &file, std::span<const std::string_view> args,
                         std::ostream &out, std::ostream &err) {
    VersionOptions options;
    for (const std::string_view arg : args) {
        if (arg == "--dry-run" && !options.dry_run) {
            options.dry_run = true;
        } else if (arg == "--release" && !options.release) {
            options.release = true;
        } else {
            return usageError("version takes only --dry-run and --release, got '" + std::string(arg) + "'", err);
        }
    }

    const std::optional<Project> project = loadProjectFor(file, err);
    if (!project) return kExitProject;

    // Without a date there is no Changelog section to write.
    const std::optional<std::string> date = dateFor(err);
    if (!date) return kExitWrite;

    return runVersion(*project, options, *date, writeFileAtomically, out, err);
}

}  // namespace

int run(std::span<const std::string_view> args, std::ostream &out, std::ostream &err) {
    std::optional<std::filesystem::path> file;
    std::size_t index = 0;

    for (; index < args.size(); ++index) {
        const std::string_view option = args[index];

        if (option == "--version" || option == "-V") {
            out << "notch " << kVersion << '\n';
            return kExitOk;
        }

        if (option == "--help" || option == "-h") {
            out << kUsage;
            return kExitOk;
        }

        if (option == "--file" || option == "-f") {
            if (file) return usageError("--file given more than once", err);
            if (index + 1 == args.size()) return usageError("--file needs a path", err);

            file = std::filesystem::path(args[++index]);
            continue;
        }

        break;
    }

    if (index == args.size()) {
        out << kUsage;
        return kExitOk;
    }

    const std::string_view subcommand = args[index];
    const std::span<const std::string_view> rest = args.subspan(index + 1);

    if (subcommand == "project") {
        if (!rest.empty()) return usageError("project takes no arguments, got '" + std::string(rest.front()) + "'", err);

        return runProject(file, out, err);
    }

    if (subcommand == "run") return runRun(file, rest, out, err);

    if (subcommand == "version") return runVersionSubcommand(file, rest, out, err);

    return unknownArgument(subcommand, err);
}

}  // namespace notch
