#ifndef NOTCH_DEPENDENCY_GRAPH_H_
#define NOTCH_DEPENDENCY_GRAPH_H_

// Internal to notch_core: cycle detection over Target Dependencies.

#include <map>
#include <string>
#include <vector>

namespace notch {

// graph maps each Target name to the Targets it depends on, in file order.
// Callers pass only edges that name an existing Target and are not
// self-edges. Returns at most one cycle per Target t: the one that starts
// and ends at t and passes only through Targets alphabetically after t,
// found by following edges in file order and stopping at the first edge
// back to t, e.g. {"a", "b", "a"}. A Target with no such cycle gets none,
// so a cycle is reported once, at its alphabetically first Target. Cycles
// are sorted by that first Target.
std::vector<std::vector<std::string>> findDependencyCycles(
        const std::map<std::string, std::vector<std::string>> &graph);

}  // namespace notch

#endif  // NOTCH_DEPENDENCY_GRAPH_H_
