#include "notch/dependency_graph.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace notch {
namespace {

constexpr int kUnvisited = -1;

// The graph with Targets numbered alphabetically; edges to names absent as
// keys are dropped.
struct IndexedGraph {
    std::vector<std::string> names;
    std::vector<std::vector<int>> edges;
};

// A depth-first search position: a node and the next of its edges to follow.
struct Frame {
    int node;
    std::size_t next_edge;
};

IndexedGraph indexGraph(const std::map<std::string, std::vector<std::string>> &graph) {
    IndexedGraph indexed;
    std::map<std::string, int> index_of;
    for (const auto &[name, dependencies] : graph) {
        index_of.emplace(name, static_cast<int>(indexed.names.size()));
        indexed.names.push_back(name);
    }

    indexed.edges.resize(indexed.names.size());
    for (const auto &[name, dependencies] : graph) {
        std::vector<int> &edges = indexed.edges[index_of.at(name)];
        for (const std::string &dependency : dependencies) {
            const auto found = index_of.find(dependency);
            if (found != index_of.end()) edges.push_back(found->second);
        }
    }

    return indexed;
}

// Tarjan's algorithm, iterative. Returns the component id of every node.
std::vector<int> findComponents(const IndexedGraph &graph) {
    const int node_count = static_cast<int>(graph.names.size());
    std::vector<int> component(node_count, kUnvisited);
    std::vector<int> order(node_count, kUnvisited);
    std::vector<int> low_link(node_count, 0);
    std::vector<bool> on_stack(node_count, false);
    std::vector<int> stack;
    std::vector<Frame> frames;
    int next_order = 0;
    int next_component = 0;

    for (int root = 0; root < node_count; ++root) {
        if (order[root] != kUnvisited) continue;

        frames.push_back({root, 0});
        order[root] = low_link[root] = next_order++;
        stack.push_back(root);
        on_stack[root] = true;

        while (!frames.empty()) {
            Frame &frame = frames.back();
            const int node = frame.node;

            if (frame.next_edge < graph.edges[node].size()) {
                const int next = graph.edges[node][frame.next_edge++];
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
                int member = kUnvisited;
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
                const int parent = frames.back().node;
                low_link[parent] = std::min(low_link[parent], low_link[node]);
            }
        }
    }

    return component;
}

// Walks from start along edges in file order, staying inside start's
// component, until an edge leads back to start. Returns that path with start
// at both ends.
std::vector<std::string> walkCycle(const IndexedGraph &graph, const std::vector<int> &component, int start) {
    std::vector<bool> visited(graph.names.size(), false);
    std::vector<Frame> frames = {{start, 0}};
    visited[start] = true;

    while (!frames.empty()) {
        Frame &frame = frames.back();
        const std::vector<int> &edges = graph.edges[frame.node];

        if (frame.next_edge == edges.size()) {
            frames.pop_back();
            continue;
        }

        const int next = edges[frame.next_edge++];
        if (next == start) break;
        if (visited[next] || component[next] != component[start]) continue;

        visited[next] = true;
        frames.push_back({next, 0});
    }

    std::vector<std::string> cycle;
    cycle.reserve(frames.size() + 1);
    for (const Frame &frame : frames) {
        cycle.push_back(graph.names[frame.node]);
    }
    cycle.push_back(graph.names[start]);

    return cycle;
}

}  // namespace

std::vector<std::vector<std::string>> findDependencyCycles(
        const std::map<std::string, std::vector<std::string>> &graph) {
    const IndexedGraph indexed = indexGraph(graph);
    const std::vector<int> component = findComponents(indexed);

    std::vector<int> component_size(indexed.names.size(), 0);
    for (const int id : component) {
        ++component_size[id];
    }

    // Nodes are numbered alphabetically, so the first node met in each
    // component is its alphabetically first Target, and cycles come out sorted.
    std::vector<std::vector<std::string>> cycles;
    std::vector<bool> reported(indexed.names.size(), false);
    for (int node = 0; node < static_cast<int>(indexed.names.size()); ++node) {
        const int id = component[node];
        if (reported[id] || component_size[id] < 2) continue;

        reported[id] = true;
        cycles.push_back(walkCycle(indexed, component, node));
    }

    return cycles;
}

}  // namespace notch
