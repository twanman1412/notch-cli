#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "notch/project.h"
#include "notch/runner.h"

namespace notch {
namespace {

using Names = std::vector<std::string>;

// A Project whose Targets each have one Step and the given Dependencies.
Project projectWith(const std::map<std::string, Names> &dependencies) {
    Project project;
    project.name = "demo";
    project.version = "1.0.0";
    for (const auto &[name, depends_on] : dependencies) {
        project.targets[name] = Target{name, "", {"echo " + name}, "", {}, depends_on};
    }

    return project;
}

TEST(RunOrderTest, ATargetWithNoDependenciesRunsAlone) {
    const Project project = projectWith({{"a", {}}, {"b", {}}});

    EXPECT_EQ(runOrder(project, Names{"a"}), (Names{"a"}));
}

TEST(RunOrderTest, DependenciesRunFirstInDependsOnOrder) {
    const Project project = projectWith({{"a", {}}, {"b", {}}, {"c", {"a", "b"}}});

    EXPECT_EQ(runOrder(project, Names{"c"}), (Names{"a", "b", "c"}));
}

TEST(RunOrderTest, DependsOnOrderWinsOverAlphabeticalOrder) {
    const Project project = projectWith({{"a", {}}, {"b", {}}, {"c", {"b", "a"}}});

    EXPECT_EQ(runOrder(project, Names{"c"}), (Names{"b", "a", "c"}));
}

TEST(RunOrderTest, DependenciesAreWalkedDepthFirst) {
    const Project project = projectWith({{"a", {}}, {"b", {"a"}}, {"c", {}}, {"d", {"b", "c"}}});

    EXPECT_EQ(runOrder(project, Names{"d"}), (Names{"a", "b", "c", "d"}));
}

TEST(RunOrderTest, ASharedDependencyInADiamondRunsOnce) {
    const Project project = projectWith({{"a", {}}, {"b", {"a"}}, {"c", {"a"}}, {"d", {"b", "c"}}});

    EXPECT_EQ(runOrder(project, Names{"d"}), (Names{"a", "b", "c", "d"}));
}

TEST(RunOrderTest, NamedTargetsRunInCommandLineOrder) {
    const Project project = projectWith({{"x", {}}, {"y", {}}});

    EXPECT_EQ(runOrder(project, Names{"x", "y"}), (Names{"x", "y"}));
    EXPECT_EQ(runOrder(project, Names{"y", "x"}), (Names{"y", "x"}));
}

TEST(RunOrderTest, ATargetNamedTwiceRunsOnce) {
    const Project project = projectWith({{"a", {}}});

    EXPECT_EQ(runOrder(project, Names{"a", "a"}), (Names{"a"}));
}

TEST(RunOrderTest, ANamedTargetAlreadyRunAsADependencyRunsOnce) {
    const Project project = projectWith({{"a", {}}, {"b", {"a"}}});

    EXPECT_EQ(runOrder(project, Names{"b", "a"}), (Names{"a", "b"}));
}

TEST(RunOrderTest, ALaterNamedTargetSharingADependencyDoesNotRepeatIt) {
    const Project project = projectWith({{"a", {}}, {"b", {"a"}}, {"c", {"a"}}});

    EXPECT_EQ(runOrder(project, Names{"b", "c"}), (Names{"a", "b", "c"}));
}

TEST(RunOrderTest, NoNamedTargetsGiveAnEmptyOrder) {
    const Project project = projectWith({{"a", {}}});

    EXPECT_EQ(runOrder(project, Names{}), (Names{}));
}

}  // namespace
}  // namespace notch
