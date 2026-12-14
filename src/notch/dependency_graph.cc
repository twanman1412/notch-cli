#include "notch/dependency_graph.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace notch {
namespace {

constexpr std::size_t kUnvisited = std::numeric_limits<std::size_t>::max();

// The graph with Targets numbered alphabetically; edges to names absent as
// keys are dropped.
struct IndexedGraph {
    std::vector<std::string> names;
    std::vector<std::vector<std::size_t>> edges;
};

// A depth-first search position: a node and the next of its edges to follow.
struct Frame {
    std::size_t node;
    std::size_t next_edge;
};

IndexedGraph indexGraph(const std::map<std::string, std::vector<std::string>> &graph) {
    IndexedGraph indexed;
    std::map<std::string, std::size_t> index_of;
    for (const auto &[name, dependencies] : graph) {
        index_of.emplace(name, indexed.names.size());
        indexed.names.push_back(name);
    }

    indexed.edges.resize(indexed.names.size());
    for (const auto &[name, dependencies] : graph) {
        std::vector<std::size_t> &edges = indexed.edges[index_of.at(name)];
        for (const std::string &dependency : dependencies) {
            const auto found = index_of.find(dependency);
            if (found != index_of.end()) {
                edges.push_back(found->second);
            }
        }
    }

    return indexed;
}

// Tarjan's algorithm, iterative. Returns the component id of every node.
std::vector<std::size_t> findComponents(const IndexedGraph &graph) {
    const std::size_t node_count = graph.names.size();
    std::vector<std::size_t> component(node_count, kUnvisited);
    std::vector<std::size_t> order(node_count, kUnvisited);
    std::vector<std::size_t> low_link(node_count, 0);
    std::vector<bool> on_stack(node_count, false);
    std::vector<std::size_t> stack;
    std::vector<Frame> frames;
    std::size_t next_order = 0;
    std::size_t next_component = 0;

    for (std::size_t root = 0; root < node_count; ++root) {
        if (order[root] != kUnvisited) continue;

        frames.push_back({root, 0});
        order[root] = low_link[root] = next_order++;
        stack.push_back(root);
        on_stack[root] = true;

        while (!frames.empty()) {
            Frame &frame = frames.back();
            const std::size_t node = frame.node;

            if (frame.next_edge < graph.edges[node].size()) {
                const std::size_t next = graph.edges[node][frame.next_edge++];
                if (order[next] == kUnvisited) {
                    order[next] = low_link[next] = next_order++;
                    stack.push_back(next);
                    on_stack[next] = true;
                    frames.push_back({next, 0});
                } else if (on_stack[next]) {
                    low_link[node] = std::min(low_link[node], order[next]);
                }
                continue;
            }

            if (low_link[node] == order[node]) {
                std::size_t member = kUnvisited;
                while (member != node) {
                    member = stack.back();
                    stack.pop_back();
                    on_stack[member] = false;
                    component[member] = next_component;
                }
                ++next_component;
            }

            frames.pop_back();
            if (!frames.empty()) {
                const std::size_t parent = frames.back().node;
                low_link[parent] = std::min(low_link[parent], low_link[node]);
            }
        }
    }

    return component;
}

// The incoming edges of every node of graph.
std::vector<std::vector<std::size_t>> reverseEdges(const IndexedGraph &graph) {
    std::vector<std::vector<std::size_t>> reverse(graph.names.size());
    for (std::size_t node = 0; node < graph.edges.size(); ++node) {
        for (const std::size_t next : graph.edges[node]) {
            reverse[next].push_back(node);
        }
    }

    return reverse;
}

// Finds the cycles of a graph one start node at a time. Marks are stamped
// with the start node, so they need no clearing between starts.
class CycleFinder {
public:
    explicit CycleFinder(const IndexedGraph &graph)
        : graph_(graph),
          reverse_(reverseEdges(graph)),
          component_(findComponents(graph)),
          component_size_(graph.names.size(), 0),
          walked_(graph.names.size(), kUnvisited),
          reaches_start_(graph.names.size(), kUnvisited) {
        for (const std::size_t id : component_) {
            ++component_size_[id];
        }
    }

    // Returns the cycle that starts and ends at start and passes only
    // through nodes after it, walking edges in file order and stopping at
    // the first edge back to start. Returns an empty path when there is none.
    //
    // The walk is a depth-first search. Alongside it, one edge per step, a
    // backward search collects the nodes that can reach start. Once that
    // search is done, the walk enters only those nodes: any other node is a
    // dead end whose subtree holds none of them, so skipping it leaves the
    // path unchanged. Each start then costs about the smaller of its forward
    // and its backward reach.
    std::vector<std::string> cycleFrom(std::size_t start) {
        if (component_size_[component_[start]] < 2) return {};

        std::vector<Frame> frames = {{start, 0}};
        walked_[start] = start;
        std::vector<Frame> backward = {{start, 0}};
        reaches_start_[start] = start;

        while (!frames.empty()) {
            Frame &frame = frames.back();
            const std::vector<std::size_t> &edges = graph_.edges[frame.node];

            if (frame.next_edge == edges.size()) {
                frames.pop_back();
            } else {
                const std::size_t next = edges[frame.next_edge++];
                if (next == start) return pathOf(frames, start);

                const bool enterable = backward.empty() ? reaches_start_[next] == start : isAfter(next, start);
                if (enterable && walked_[next] != start) {
                    walked_[next] = start;
                    frames.push_back({next, 0});
                }
            }

            if (!backward.empty()) {
                stepBackward(backward, start);
            }
        }

        return {};
    }

private:
    // True when node is in start's component and sorts after start.
    bool isAfter(std::size_t node, std::size_t start) const {
        return node > start && component_[node] == component_[start];
    }

    // Follows one incoming edge of the backward search from start, marking
    // the node it leads from. Leaves backward empty once the search is done.
    void stepBackward(std::vector<Frame> &backward, std::size_t start) {
        Frame &frame = backward.back();
        const std::vector<std::size_t> &edges = reverse_[frame.node];

        if (frame.next_edge == edges.size()) {
            backward.pop_back();
            return;
        }

        const std::size_t previous = edges[frame.next_edge++];
        if (isAfter(previous, start) && reaches_start_[previous] != start) {
            reaches_start_[previous] = start;
            backward.push_back({previous, 0});
        }
    }

    // The names along frames, then start again to close the cycle.
    std::vector<std::string> pathOf(const std::vector<Frame> &frames, std::size_t start) const {
        std::vector<std::string> cycle;
        cycle.reserve(frames.size() + 1);
        for (const Frame &frame : frames) {
            cycle.push_back(graph_.names[frame.node]);
        }
        cycle.push_back(graph_.names[start]);

        return cycle;
    }

    const IndexedGraph &graph_;
    std::vector<std::vector<std::size_t>> reverse_;
    std::vector<std::size_t> component_;
    std::vector<std::size_t> component_size_;
    std::vector<std::size_t> walked_;
    std::vector<std::size_t> reaches_start_;
};

}  // namespace

std::vector<std::vector<std::string>> findDependencyCycles(
        const std::map<std::string, std::vector<std::string>> &graph) {
    const IndexedGraph indexed = indexGraph(graph);
    CycleFinder finder(indexed);

    // Nodes are numbered alphabetically, so cycles come out sorted by their
    // first Target.
    std::vector<std::vector<std::string>> cycles;
    for (std::size_t node = 0; node < indexed.names.size(); ++node) {
        std::vector<std::string> cycle = finder.cycleFrom(node);
        if (!cycle.empty()) {
            cycles.push_back(std::move(cycle));
        }
    }

    return cycles;
}

}  // namespace notch
