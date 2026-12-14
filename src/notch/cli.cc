#include "notch/cli.h"

#include <ostream>
#include <span>
#include <string_view>

#include "notch/version.h"

namespace notch {
namespace {

constexpr std::string_view kUsage =
        "Usage: notch [--help] [--version]\n"
        "\n"
        "Project-agnostic project manager: run targets and version from Conventional Commits.\n";

}  // namespace

int run(std::span<const std::string_view> args, std::ostream &out, std::ostream &err) {
    if (args.empty()) {
        out << kUsage;
        return kExitOk;
    }

    const std::string_view command = args.front();

    if (command == "--version" || command == "-V") {
        out << "notch " << kVersion << '\n';
        return kExitOk;
    }

    if (command == "--help" || command == "-h") {
        out << kUsage;
        return kExitOk;
    }

    err << "notch: unknown option or command '" << command << "'\n\n"
        << kUsage;
    return kExitUsage;
}

}  // namespace notch
