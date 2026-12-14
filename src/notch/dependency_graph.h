#ifndef NOTCH_DEPENDENCY_GRAPH_H_
#define NOTCH_DEPENDENCY_GRAPH_H_

// Internal to notch_core: cycle detection over Target Dependencies.

#include <map>
#include <string>
#include <vector>

namespace notch {

// graph maps each Target name to the Targets it depends on, in file order.
// Callers pass only edges that name an existing Target and are not
// self-edges. Returns one cycle per strongly connected component of more
// than one Target, each as the path starting and ending with the
// component's alphabetically first Target, e.g. {"a", "b", "a"}. Cycles
// are sorted by that first Target.
std::vector<std::vector<std::string>> findDependencyCycles(
        const std::map<std::string, std::vector<std::string>> &graph);

}  // namespace notch

#endif  // NOTCH_DEPENDENCY_GRAPH_H_
