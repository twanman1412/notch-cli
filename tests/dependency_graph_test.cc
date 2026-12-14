#include "notch/dependency_graph.h"

#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace notch {
namespace {

using Graph = std::map<std::string, std::vector<std::string>>;
using Cycles = std::vector<std::vector<std::string>>;

TEST(DependencyGraphTest, EmptyGraphHasNoCycles) {
    EXPECT_EQ(findDependencyCycles({}), Cycles{});
}

TEST(DependencyGraphTest, TargetsWithoutEdgesHaveNoCycles) {
    const Graph graph = {{"a", {}}, {"b", {}}};

    EXPECT_EQ(findDependencyCycles(graph), Cycles{});
}

TEST(DependencyGraphTest, ChainHasNoCycles) {
    const Graph graph = {{"a", {"b"}}, {"b", {"c"}}, {"c", {}}};

    EXPECT_EQ(findDependencyCycles(graph), Cycles{});
}

TEST(DependencyGraphTest, DiamondHasNoCycles) {
    const Graph graph = {{"a", {"b", "c"}}, {"b", {"d"}}, {"c", {"d"}}, {"d", {}}};

    EXPECT_EQ(findDependencyCycles(graph), Cycles{});
}

TEST(DependencyGraphTest, TwoTargetCycleStartsWithTheFirstTarget) {
    const Graph graph = {{"a", {"b"}}, {"b", {"a"}}};

    EXPECT_EQ(findDependencyCycles(graph), (Cycles{{"a", "b", "a"}}));
}

TEST(DependencyGraphTest, ThreeTargetCycleStartsWithTheAlphabeticallyFirstTarget) {
    const Graph graph = {{"b", {"c"}}, {"c", {"a"}}, {"a", {"b"}}};

    EXPECT_EQ(findDependencyCycles(graph), (Cycles{{"a", "b", "c", "a"}}));
}

TEST(DependencyGraphTest, CycleReachedFromOutsideExcludesTheOutsideTarget) {
    const Graph graph = {{"a", {"c"}}, {"c", {"d"}}, {"d", {"c"}}};

    EXPECT_EQ(findDependencyCycles(graph), (Cycles{{"c", "d", "c"}}));
}

TEST(DependencyGraphTest, DisjointCyclesAreBothReportedSortedByFirstTarget) {
    const Graph graph = {{"x", {"y"}}, {"y", {"x"}}, {"b", {"a"}}, {"a", {"b"}}};

    EXPECT_EQ(findDependencyCycles(graph), (Cycles{{"a", "b", "a"}, {"x", "y", "x"}}));
}

TEST(DependencyGraphTest, TwoCyclesThroughTheSameFirstTargetAreReportedOnceFollowingFileOrder) {
    const Graph graph = {{"a", {"b", "c"}}, {"b", {"a"}}, {"c", {"a"}}};

    EXPECT_EQ(findDependencyCycles(graph), (Cycles{{"a", "b", "a"}}));
}

TEST(DependencyGraphTest, OverlappingCyclesAreEachReportedAtTheirFirstTarget) {
    const Graph graph = {{"a", {"b"}}, {"b", {"a", "c"}}, {"c", {"b"}}};

    EXPECT_EQ(findDependencyCycles(graph), (Cycles{{"a", "b", "a"}, {"b", "c", "b"}}));
}

TEST(DependencyGraphTest, CycleOfALaterTargetSkipsEdgesToEarlierTargets) {
    const Graph graph = {{"a", {"b"}}, {"b", {"a", "c"}}, {"c", {"a", "b"}}};

    EXPECT_EQ(findDependencyCycles(graph), (Cycles{{"a", "b", "a"}, {"b", "c", "b"}}));
}

TEST(DependencyGraphTest, CycleOnlyThroughAnEarlierTargetIsNotReportedAgain) {
    const Graph graph = {{"a", {"b"}}, {"b", {"c"}}, {"c", {"a", "d"}}, {"d", {"a"}}};

    EXPECT_EQ(findDependencyCycles(graph), (Cycles{{"a", "b", "c", "a"}}));
}

TEST(DependencyGraphTest, CyclePathFollowsTheFirstDeclaredEdgeInsideTheComponent) {
    const Graph graph = {{"a", {"c", "b"}}, {"b", {"c"}}, {"c", {"a"}}};

    EXPECT_EQ(findDependencyCycles(graph), (Cycles{{"a", "c", "a"}}));
}

TEST(DependencyGraphTest, CyclePathSkipsEdgesLeavingTheComponent) {
    const Graph graph = {{"a", {"x", "b"}}, {"b", {"a"}}, {"x", {}}};

    EXPECT_EQ(findDependencyCycles(graph), (Cycles{{"a", "b", "a"}}));
}

TEST(DependencyGraphTest, CyclePathBacktracksOutOfAnInnerLoop) {
    const Graph graph = {{"a", {"b"}}, {"b", {"c", "d"}}, {"c", {"b"}}, {"d", {"a"}}};

    EXPECT_EQ(findDependencyCycles(graph), (Cycles{{"a", "b", "d", "a"}, {"b", "c", "b"}}));
}

TEST(DependencyGraphTest, EdgesToNamesAbsentAsKeysAreTolerated) {
    const Graph graph = {{"a", {"ghost", "b"}}, {"b", {"a"}}};

    EXPECT_EQ(findDependencyCycles(graph), (Cycles{{"a", "b", "a"}}));
}

std::string targetName(int index) {
    std::string name = std::to_string(index);

    return std::string(6 - name.size(), '0') + name;
}

TEST(DependencyGraphTest, LongChainDoesNotOverflowTheStack) {
    constexpr int kLength = 200000;
    Graph graph;
    for (int i = 0; i < kLength - 1; ++i) {
        graph[targetName(i)] = {targetName(i + 1)};
    }
    graph[targetName(kLength - 1)] = {};

    EXPECT_EQ(findDependencyCycles(graph), Cycles{});
}

TEST(DependencyGraphTest, LongCycleIsReportedWhole) {
    constexpr int kLength = 200000;
    Graph graph;
    for (int i = 0; i < kLength; ++i) {
        graph[targetName(i)] = {targetName((i + 1) % kLength)};
    }

    const Cycles cycles = findDependencyCycles(graph);

    ASSERT_EQ(cycles.size(), 1u);
    ASSERT_EQ(cycles[0].size(), static_cast<std::size_t>(kLength + 1));
    EXPECT_EQ(cycles[0].front(), targetName(0));
    EXPECT_EQ(cycles[0][1], targetName(1));
    EXPECT_EQ(cycles[0].back(), targetName(0));
}

TEST(DependencyGraphTest, LongCycleAgainstAlphabeticalOrderIsReportedWhole) {
    constexpr int kLength = 200000;
    Graph graph;
    for (int i = 0; i < kLength; ++i) {
        graph[targetName(i)] = {targetName((i + kLength - 1) % kLength)};
    }

    const Cycles cycles = findDependencyCycles(graph);

    ASSERT_EQ(cycles.size(), 1u);
    ASSERT_EQ(cycles[0].size(), static_cast<std::size_t>(kLength + 1));
    EXPECT_EQ(cycles[0].front(), targetName(0));
    EXPECT_EQ(cycles[0][1], targetName(kLength - 1));
    EXPECT_EQ(cycles[0].back(), targetName(0));
}

}  // namespace
}  // namespace notch
