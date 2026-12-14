#include "notch/project_printer.h"

#include <algorithm>
#include <cstddef>
#include <ostream>
#include <string>

#include "notch/project.h"

namespace notch {
namespace {

std::size_t longestTargetName(const Project &project) {
    std::size_t longest = 0;
    for (const auto &[name, target] : project.targets) {
        longest = std::max(longest, name.size());
    }

    return longest;
}

void printTargets(const Project &project, std::ostream &out) {
    if (project.targets.empty()) {
        out << "targets: none\n";
        return;
    }

    const std::size_t width = longestTargetName(project);

    out << "targets:\n";
    for (const auto &[name, target] : project.targets) {
        out << "  " << name;
        if (!target.description.empty()) {
            out << std::string(width - name.size(), ' ') << "  " << target.description;
        }
        out << '\n';
    }
}

}  // namespace

void printProject(const Project &project, std::ostream &out) {
    out << "name: " << project.name << '\n';
    out << "version: " << project.version << '\n';
    if (!project.description.empty()) {
        out << "description: " << project.description << '\n';
    }
    out << "root: " << project.root.string() << '\n';
    out << "file: " << project.file.string() << '\n';

    out << '\n';
    printTargets(project, out);
}

}  // namespace notch
