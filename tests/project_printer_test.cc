#include "notch/project_printer.h"

#include <filesystem>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

#include "notch/project.h"

namespace notch {
namespace {

Target target(const std::string &name, const std::string &description) {
    Target result;
    result.name = name;
    result.description = description;
    result.steps = {"make " + name};

    return result;
}

Project project(const std::string &description) {
    Project result;
    result.file = std::filesystem::path("/home/dev/notch/notch.toml");
    result.root = result.file.parent_path();
    result.name = "notch";
    result.version = "0.1.0";
    result.description = description;

    return result;
}

void add(Project &project, const Target &target) {
    project.targets.emplace(target.name, target);
}

std::string print(const Project &project) {
    std::ostringstream out;
    printProject(project, out);

    return out.str();
}

TEST(ProjectPrinterTest, PrintsTheSpecExampleExactly) {
    Project example = project("Project-agnostic project manager");
    add(example, target("test:unit", ""));
    add(example, target("test", "Run every test"));
    add(example, target("build", "Debug build, warnings as errors"));

    const std::string output = print(example);

    EXPECT_EQ(output,
              "name: notch\n"
              "version: 0.1.0\n"
              "description: Project-agnostic project manager\n"
              "root: /home/dev/notch\n"
              "file: /home/dev/notch/notch.toml\n"
              "\n"
              "targets:\n"
              "  build      Debug build, warnings as errors\n"
              "  test       Run every test\n"
              "  test:unit\n");
}

TEST(ProjectPrinterTest, WithoutADescriptionLeavesOutTheDescriptionLine) {
    Project bare = project("");
    add(bare, target("build", "Build it"));

    const std::string output = print(bare);

    EXPECT_EQ(output,
              "name: notch\n"
              "version: 0.1.0\n"
              "root: /home/dev/notch\n"
              "file: /home/dev/notch/notch.toml\n"
              "\n"
              "targets:\n"
              "  build  Build it\n");
}

TEST(ProjectPrinterTest, WithoutTargetsPrintsTargetsNone) {
    const Project bare = project("");

    const std::string output = print(bare);

    EXPECT_EQ(output,
              "name: notch\n"
              "version: 0.1.0\n"
              "root: /home/dev/notch\n"
              "file: /home/dev/notch/notch.toml\n"
              "\n"
              "targets: none\n");
}

TEST(ProjectPrinterTest, TargetsWithoutDescriptionsArePrintedAsNamesAlone) {
    Project plain = project("");
    add(plain, target("a", ""));
    add(plain, target("build_debug-2", ""));

    const std::string output = print(plain);

    EXPECT_EQ(output,
              "name: notch\n"
              "version: 0.1.0\n"
              "root: /home/dev/notch\n"
              "file: /home/dev/notch/notch.toml\n"
              "\n"
              "targets:\n"
              "  a\n"
              "  build_debug-2\n");
}

TEST(ProjectPrinterTest, PadsNamesToTheLongestNameAmongAllTargets) {
    Project mixed = project("");
    add(mixed, target("a", "First"));
    add(mixed, target("lint:format", ""));
    add(mixed, target("zz", "Last"));

    const std::string output = print(mixed);

    EXPECT_EQ(output,
              "name: notch\n"
              "version: 0.1.0\n"
              "root: /home/dev/notch\n"
              "file: /home/dev/notch/notch.toml\n"
              "\n"
              "targets:\n"
              "  a            First\n"
              "  lint:format\n"
              "  zz           Last\n");
}

}  // namespace
}  // namespace notch
