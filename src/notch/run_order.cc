#include <set>
#include <span>
#include <string>
#include <vector>

#include "notch/project.h"
#include "notch/runner.h"

namespace notch {
namespace {

// Appends name's Dependencies, depth-first in depends_on order, then name
// itself, skipping every Target already in visited. The loader has rejected
// cycles and unknown Dependencies, so the recursion ends.
void visit(const Project &project, const std::string &name, std::set<std::string> &visited,
           std::vector<std::string> &order) {
    if (!visited.insert(name).second) return;

    for (const std::string &dependency : project.targets.at(name).depends_on) {
        visit(project, dependency, visited, order);
    }

    order.push_back(name);
}

}  // namespace

std::vector<std::string> runOrder(const Project &project, std::span<const std::string> targets) {
    std::set<std::string> visited;
    std::vector<std::string> order;
    for (const std::string &name : targets) {
        visit(project, name, visited, order);
    }

    return order;
}

}  // namespace notch
