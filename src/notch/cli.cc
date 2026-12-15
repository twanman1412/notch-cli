#include "notch/cli.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <ostream>
#include <span>
#include <string>
#include <string_view>

#include "notch/project.h"
#include "notch/project_printer.h"
#include "notch/version.h"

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
        "  project             print the Project as notch understands it\n";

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

    return unknownArgument(subcommand, err);
}

}  // namespace notch
