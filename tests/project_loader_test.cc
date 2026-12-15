#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <gtest/gtest.h>

#include "notch/project.h"
#include "test_support.h"

namespace notch {
namespace {

// The smallest valid [project] table, on lines 1 to 3.
constexpr std::string_view kProjectTable =
        "[project]\n"
        "name = \"notch\"\n"
        "version = \"0.1.0\"\n";

// Writes content as notch.toml in temp and loads it.
Project loadContent(const TempDir &temp, std::string_view content) {
    return loadProject(temp.write("notch.toml", content));
}

// Writes content as notch.toml in temp, loads it, and returns its diagnostics
// as "<line>:<column>: <message>", in the order ProjectError gives them. Every
// diagnostic must name the file. Fails the test when loading succeeds.
std::vector<std::string> problemsIn(const TempDir &temp, std::string_view content) {
    const auto file = temp.write("notch.toml", content);

    try {
        loadProject(file);
    } catch (const ProjectError &error) {
        std::vector<std::string> problems;
        for (const Diagnostic &diagnostic : error.diagnostics()) {
            EXPECT_EQ(diagnostic.file, file);
            problems.push_back(std::to_string(diagnostic.line) + ":" + std::to_string(diagnostic.column) + ": " + diagnostic.message);
        }
        return problems;
    }

    ADD_FAILURE() << "loadProject accepted:\n"
                  << content;
    return {};
}

// Loads kProjectTable followed by one Target table, starting on line 5.
std::vector<std::string> targetProblems(const TempDir &temp, std::string_view target) {
    return problemsIn(temp, std::string(kProjectTable) + "\n" + std::string(target));
}

// Loads kProjectTable followed by one Target table, starting on line 5.
Project loadTarget(const TempDir &temp, std::string_view target) {
    return loadContent(temp, std::string(kProjectTable) + "\n" + std::string(target));
}

// Valid files

TEST(ProjectLoaderTest, LoadsTheBehaviourExample) {
    const TempDir temp;
    const auto file = temp.write("notch.toml",
                                 "[project]\n"
                                 "name = \"notch\"\n"
                                 "version = \"0.1.0\"\n"
                                 "description = \"Project-agnostic project manager\"\n"
                                 "\n"
                                 "[targets.build]\n"
                                 "description = \"Debug build, warnings as errors\"\n"
                                 "command = [\n"
                                 "    \"cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug\",\n"
                                 "    \"cmake --build build/debug\",\n"
                                 "]\n"
                                 "\n"
                                 "[targets.test]\n"
                                 "description = \"Run every test\"\n"
                                 "command = \"ctest --test-dir build/debug --output-on-failure\"\n"
                                 "depends_on = [\"build\"]\n"
                                 "\n"
                                 "[targets.\"test:unit\"]\n"
                                 "command = \"ctest --test-dir build/debug -L unit\"\n"
                                 "cwd = \"tests\"\n"
                                 "env = { GTEST_COLOR = \"yes\" }\n"
                                 "depends_on = [\"build\"]\n");

    const Project project = loadProject(file);

    EXPECT_EQ(project.file, file);
    EXPECT_EQ(project.root, temp.path());
    EXPECT_EQ(project.name, "notch");
    EXPECT_EQ(project.version, "0.1.0");
    EXPECT_EQ(project.description, "Project-agnostic project manager");
    ASSERT_EQ(project.targets.size(), 3U);

    const Target &build = project.targets.at("build");
    EXPECT_EQ(build.name, "build");
    EXPECT_EQ(build.description, "Debug build, warnings as errors");
    EXPECT_EQ(build.steps, (std::vector<std::string>{"cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug", "cmake --build build/debug"}));
    EXPECT_EQ(build.cwd, std::filesystem::path());
    EXPECT_TRUE(build.env.empty());
    EXPECT_TRUE(build.depends_on.empty());

    const Target &test = project.targets.at("test");
    EXPECT_EQ(test.description, "Run every test");
    EXPECT_EQ(test.steps, std::vector<std::string>{"ctest --test-dir build/debug --output-on-failure"});
    EXPECT_EQ(test.depends_on, std::vector<std::string>{"build"});

    const Target &unit = project.targets.at("test:unit");
    EXPECT_EQ(unit.name, "test:unit");
    EXPECT_EQ(unit.description, "");
    EXPECT_EQ(unit.steps, std::vector<std::string>{"ctest --test-dir build/debug -L unit"});
    EXPECT_EQ(unit.cwd, std::filesystem::path("tests"));
    EXPECT_EQ(unit.env, (std::map<std::string, std::string>{{"GTEST_COLOR", "yes"}}));
    EXPECT_EQ(unit.depends_on, std::vector<std::string>{"build"});
}

TEST(ProjectLoaderTest, LoadsAProjectTableAloneWithNoTargets) {
    const TempDir temp;

    const Project project = loadContent(temp, kProjectTable);

    EXPECT_EQ(project.name, "notch");
    EXPECT_EQ(project.version, "0.1.0");
    EXPECT_EQ(project.description, "");
    EXPECT_TRUE(project.targets.empty());
}

TEST(ProjectLoaderTest, MakesARelativePathAbsoluteFromTheCurrentFolder) {
    const TempDir temp;
    const auto file = temp.write("other/notch.toml", kProjectTable);
    const ScopedCurrentPath current(temp.path());

    const Project project = loadProject("./other/../other/notch.toml");

    EXPECT_EQ(project.file, file);
    EXPECT_EQ(project.root, temp.path() / "other");
}

TEST(ProjectLoaderTest, ACommandStringIsOneStep) {
    const TempDir temp;

    const Project project = loadTarget(temp, "[targets.build]\ncommand = \"make\"\n");

    EXPECT_EQ(project.targets.at("build").steps, std::vector<std::string>{"make"});
}

TEST(ProjectLoaderTest, ACommandArrayIsItsStepsInOrder) {
    const TempDir temp;

    const Project project = loadTarget(temp, "[targets.build]\ncommand = [\"a\", \"b\"]\n");

    EXPECT_EQ(project.targets.at("build").steps, (std::vector<std::string>{"a", "b"}));
}

TEST(ProjectLoaderTest, NormalizesCwd) {
    const std::vector<std::pair<std::string, std::filesystem::path>> cases = {
            {"tests/../src", "src"},
            {".", ""},
            {"build", "build"},
    };

    for (const auto &[cwd, expected] : cases) {
        SCOPED_TRACE(cwd);
        const TempDir temp;

        const Project project = loadTarget(temp, "[targets.build]\ncommand = \"make\"\ncwd = \"" + cwd + "\"\n");

        EXPECT_EQ(project.targets.at("build").cwd, expected);
    }
}

TEST(ProjectLoaderTest, AcceptsAnEmptyCwdAsTheProjectRoot) {
    const TempDir temp;

    const Project project = loadTarget(temp, "[targets.build]\ncommand = \"make\"\ncwd = \"\"\n");

    EXPECT_EQ(project.targets.at("build").cwd, std::filesystem::path());
}

TEST(ProjectLoaderTest, AcceptsSemVerVersions) {
    for (const std::string version : {"0.0.0", "1.2.3", "1.0.0-rc.1", "1.0.0+build.5"}) {
        SCOPED_TRACE(version);
        const TempDir temp;

        const Project project = loadContent(temp, "[project]\nname = \"notch\"\nversion = \"" + version + "\"\n");

        EXPECT_EQ(project.version, version);
    }
}

TEST(ProjectLoaderTest, AcceptsValidTargetNames) {
    const TempDir temp;

    const Project project = loadTarget(temp,
                                       "[targets.a]\ncommand = \"x\"\n"
                                       "[targets.0]\ncommand = \"x\"\n"
                                       "[targets.\"test:unit\"]\ncommand = \"x\"\n"
                                       "[targets.build_debug-2]\ncommand = \"x\"\n");

    std::vector<std::string> names;
    for (const auto &[name, target] : project.targets) {
        names.push_back(target.name);
    }
    EXPECT_EQ(names, (std::vector<std::string>{"0", "a", "build_debug-2", "test:unit"}));
}

TEST(ProjectLoaderTest, AcceptsAValidEnvironmentVariableName) {
    const TempDir temp;

    const Project project = loadTarget(temp, "[targets.build]\ncommand = \"x\"\nenv = { _A1 = \"a\" }\n");

    EXPECT_EQ(project.targets.at("build").env, (std::map<std::string, std::string>{{"_A1", "a"}}));
}

TEST(ProjectLoaderTest, AcceptsDependenciesWithoutACycle) {
    const TempDir temp;

    const Project project = loadTarget(temp,
                                       "[targets.c]\ncommand = \"x\"\ndepends_on = [\"b\", \"a\"]\n"
                                       "[targets.b]\ncommand = \"x\"\ndepends_on = [\"a\"]\n"
                                       "[targets.a]\ncommand = \"x\"\n");

    EXPECT_EQ(project.targets.at("c").depends_on, (std::vector<std::string>{"b", "a"}));
}

// Files that cannot be read or parsed

TEST(ProjectLoaderTest, AMissingFileCannotBeRead) {
    const TempDir temp;
    const ScopedCurrentPath current(temp.path());

    try {
        loadProject("missing.toml");
        FAIL() << "loadProject accepted a missing file";
    } catch (const ProjectError &error) {
        ASSERT_EQ(error.diagnostics().size(), 1U);
        const Diagnostic &diagnostic = error.diagnostics().front();
        EXPECT_EQ(diagnostic.file, std::filesystem::path());
        EXPECT_EQ(diagnostic.line, 0);
        EXPECT_EQ(diagnostic.column, 0);
        // The reason is the platform's wording: "No such file or directory" on POSIX.
        const std::string reason = std::make_error_code(std::errc::no_such_file_or_directory).message();
        EXPECT_EQ(diagnostic.message, "cannot read missing.toml: " + reason);
        EXPECT_EQ(std::string(error.what()), "notch: cannot read missing.toml: " + reason);
    }
}

TEST(ProjectLoaderTest, AFolderCannotBeRead) {
    const TempDir temp;
    temp.mkdir("folder");
    const ScopedCurrentPath current(temp.path());

    try {
        loadProject("folder");
        FAIL() << "loadProject accepted a folder";
    } catch (const ProjectError &error) {
        ASSERT_EQ(error.diagnostics().size(), 1U);
        EXPECT_EQ(error.diagnostics().front().file, std::filesystem::path());
        // The reason is the platform's wording: "Is a directory" on POSIX.
        const std::string reason = std::make_error_code(std::errc::is_a_directory).message();
        EXPECT_EQ(error.diagnostics().front().message, "cannot read folder: " + reason);
    }
}

TEST(ProjectLoaderTest, ASyntaxErrorGivesOneDiagnosticAtItsPosition) {
    const TempDir temp;
    const auto file = temp.write("notch.toml", "[project]\nname = \nversion = \"0.1.0\"\nversion = \n");

    try {
        loadProject(file);
        FAIL() << "loadProject accepted a syntax error";
    } catch (const ProjectError &error) {
        ASSERT_EQ(error.diagnostics().size(), 1U);
        const Diagnostic &diagnostic = error.diagnostics().front();
        EXPECT_EQ(diagnostic.file, file);
        EXPECT_EQ(diagnostic.line, 2);
        EXPECT_EQ(diagnostic.column, 8);
        EXPECT_NE(diagnostic.message.find("expected value"), std::string::npos) << diagnostic.message;
    }
}

// The [project] table

TEST(ProjectLoaderTest, AFileWithoutAProjectTableHasNoPosition) {
    const TempDir temp;
    const auto file = temp.write("notch.toml", "[targets.build]\ncommand = \"make\"\n");

    try {
        loadProject(file);
        FAIL() << "loadProject accepted a file without [project]";
    } catch (const ProjectError &error) {
        ASSERT_EQ(error.diagnostics().size(), 1U);
        EXPECT_STREQ(error.what(), (file.string() + ": missing required table [project]").c_str());
    }
}

TEST(ProjectLoaderTest, AnEmptyFileHasNoProjectTable) {
    const TempDir temp;

    EXPECT_EQ(problemsIn(temp, ""), std::vector<std::string>{"0:0: missing required table [project]"});
}

TEST(ProjectLoaderTest, AProjectWithoutANameIsReportedAtItsHeader) {
    const TempDir temp;

    EXPECT_EQ(problemsIn(temp, "\n[project]\nversion = \"0.1.0\"\n"),
              std::vector<std::string>{"2:1: [project] is missing required key 'name'"});
}

TEST(ProjectLoaderTest, AProjectWithoutAVersionIsReportedAtItsHeader) {
    const TempDir temp;

    EXPECT_EQ(problemsIn(temp, "[project]\nname = \"notch\"\n"),
              std::vector<std::string>{"1:1: [project] is missing required key 'version'"});
}

TEST(ProjectLoaderTest, ReportsUnknownKeysAtTheirOwnPosition) {
    const TempDir temp;

    const auto problems = problemsIn(temp,
                                     "colour = 1\n"
                                     "[project]\n"
                                     "name = \"notch\"\n"
                                     "version = \"0.1.0\"\n"
                                     "  licence = \"MIT\"\n"
                                     "[targets.build]\n"
                                     "command = \"make\"\n"
                                     "comand = \"make\"\n");

    EXPECT_EQ(problems, (std::vector<std::string>{
                                "1:1: unknown key 'colour' in the top level",
                                "5:3: unknown key 'licence' in [project]",
                                "8:1: unknown key 'comand' in [targets.build]",
                        }));
}

TEST(ProjectLoaderTest, ReportsAWrongTypeForEachProjectKey) {
    const TempDir temp;

    const auto problems = problemsIn(temp,
                                     "[project]\n"
                                     "name = 1\n"
                                     "version = 1\n"
                                     "description = [\"a\"]\n");

    EXPECT_EQ(problems, (std::vector<std::string>{
                                "2:8: name must be a string",
                                "3:11: version must be a string",
                                "4:15: description must be a string",
                        }));
}

TEST(ProjectLoaderTest, AProjectThatIsNotATableIsAWrongType) {
    const TempDir temp;

    EXPECT_EQ(problemsIn(temp, "project = \"notch\"\n"), std::vector<std::string>{"1:11: project must be a table"});
}

TEST(ProjectLoaderTest, TargetsThatAreNotATableAreAWrongType) {
    const TempDir temp;

    EXPECT_EQ(problemsIn(temp, "targets = [\"build\"]\n" + std::string(kProjectTable)),
              std::vector<std::string>{"1:11: targets must be a table"});
}

TEST(ProjectLoaderTest, RejectsInvalidProjectNamesAtTheValue) {
    for (const std::string name : {"Notch", "-notch", "my notch", ""}) {
        SCOPED_TRACE(name);
        const TempDir temp;

        const auto problems = problemsIn(temp, "[project]\nname = \"" + name + "\"\nversion = \"0.1.0\"\n");

        EXPECT_EQ(problems, std::vector<std::string>{"2:8: invalid project name '" + name +
                                                     "': use lowercase letters, digits, '-' and '_', starting with a letter or digit"});
    }
}

TEST(ProjectLoaderTest, RejectsInvalidVersionsAtTheValue) {
    for (const std::string version : {"v1.0.0", "1.0", "01.0.0", "1.0.0-"}) {
        SCOPED_TRACE(version);
        const TempDir temp;

        const auto problems = problemsIn(temp, "[project]\nname = \"notch\"\nversion = \"" + version + "\"\n");

        EXPECT_EQ(problems, std::vector<std::string>{"3:11: invalid version '" + version + "': expected a SemVer version such as 1.2.0"});
    }
}

// Targets

TEST(ProjectLoaderTest, ATargetWithoutACommandIsReportedAtItsHeader) {
    const TempDir temp;

    EXPECT_EQ(targetProblems(temp, "[targets.build]\ndescription = \"x\"\n"),
              std::vector<std::string>{"5:1: [targets.build] is missing required key 'command'"});
}

TEST(ProjectLoaderTest, ATargetThatIsNotATableIsAWrongType) {
    const TempDir temp;

    EXPECT_EQ(problemsIn(temp, "targets.build = 1\n" + std::string(kProjectTable)),
              std::vector<std::string>{"1:17: build must be a table"});
}

TEST(ProjectLoaderTest, RejectsInvalidTargetNamesAtTheKey) {
    for (const std::string name : {"Build", ":test", "-x", "a.b"}) {
        SCOPED_TRACE(name);
        const TempDir temp;

        const auto problems = targetProblems(temp, "[targets.\"" + name + "\"]\ncommand = \"x\"\n");

        EXPECT_EQ(problems, std::vector<std::string>{"5:10: invalid target name '" + name +
                                                     "': use lowercase letters, digits, '-', '_' and ':', starting with a letter or digit"});
    }
}

TEST(ProjectLoaderTest, ChecksTheKeysOfATargetWithAnInvalidName) {
    const TempDir temp;

    const auto problems = targetProblems(temp, "[targets.Build]\ncwd = \"..\"\n");

    EXPECT_EQ(problems, (std::vector<std::string>{
                                "5:1: [targets.Build] is missing required key 'command'",
                                "5:10: invalid target name 'Build': use lowercase letters, digits, '-', '_' and ':', starting with a letter or digit",
                                "6:7: cwd must be a relative path inside the project root",
                        }));
}

TEST(ProjectLoaderTest, ReportsAWrongTypeForEachTargetKey) {
    const TempDir temp;

    const auto problems = targetProblems(temp,
                                         "[targets.build]\n"
                                         "description = 1\n"
                                         "command = 1\n"
                                         "cwd = 1\n"
                                         "env = \"A=1\"\n"
                                         "depends_on = \"build\"\n");

    EXPECT_EQ(problems, (std::vector<std::string>{
                                "6:15: description must be a string",
                                "7:11: command must be a string or an array of strings",
                                "8:7: cwd must be a string",
                                "9:7: env must be a table of strings",
                                "10:14: depends_on must be an array of strings",
                        }));
}

TEST(ProjectLoaderTest, ArraysWithANonStringEntryAreAWrongType) {
    const TempDir temp;

    const auto problems = targetProblems(temp,
                                         "[targets.build]\n"
                                         "command = [\"make\", 1]\n"
                                         "depends_on = [true]\n");

    EXPECT_EQ(problems, (std::vector<std::string>{
                                "6:11: command must be a string or an array of strings",
                                "7:14: depends_on must be an array of strings",
                        }));
}

TEST(ProjectLoaderTest, AnEnvValueThatIsNotAStringIsAWrongType) {
    const TempDir temp;

    EXPECT_EQ(targetProblems(temp, "[targets.build]\ncommand = \"x\"\nenv = { A = 1 }\n"),
              std::vector<std::string>{"7:13: A must be a string"});
}

TEST(ProjectLoaderTest, RejectsEmptyCommands) {
    const std::vector<std::pair<std::string, std::string>> cases = {
            {"command = \"\"", "6:11"},
            {"command = \"   \"", "6:11"},
            {"command = []", "6:11"},
            {"command = [\"ok\", \"\"]", "6:18"},
    };

    for (const auto &[command, position] : cases) {
        SCOPED_TRACE(command);
        const TempDir temp;

        const auto problems = targetProblems(temp, "[targets.build]\n" + command + "\n");

        EXPECT_EQ(problems, std::vector<std::string>{position + ": command must not be empty"});
    }
}

TEST(ProjectLoaderTest, ReportsEachEmptyStep) {
    const TempDir temp;

    EXPECT_EQ(targetProblems(temp, "[targets.build]\ncommand = [\" \", \"ok\", \"\\t\"]\n"),
              (std::vector<std::string>{"6:12: command must not be empty", "6:23: command must not be empty"}));
}

TEST(ProjectLoaderTest, RejectsCwdOutsideTheProjectRoot) {
    for (const std::string cwd : {"/abs", "..", "a/../../b"}) {
        SCOPED_TRACE(cwd);
        const TempDir temp;

        const auto problems = targetProblems(temp, "[targets.build]\ncommand = \"x\"\ncwd = \"" + cwd + "\"\n");

        EXPECT_EQ(problems, std::vector<std::string>{"7:7: cwd must be a relative path inside the project root"});
    }
}

TEST(ProjectLoaderTest, RejectsInvalidEnvironmentVariableNamesAtTheKey) {
    for (const std::string name : {"1X", "A-B"}) {
        SCOPED_TRACE(name);
        const TempDir temp;

        const auto problems = targetProblems(temp, "[targets.build]\ncommand = \"x\"\nenv = { \"" + name + "\" = \"a\" }\n");

        EXPECT_EQ(problems, std::vector<std::string>{"7:9: invalid environment variable name '" + name + "'"});
    }
}

// Dependencies

TEST(ProjectLoaderTest, RejectsAnUnknownDependencyAtTheEntry) {
    const TempDir temp;

    EXPECT_EQ(targetProblems(temp, "[targets.build]\ncommand = \"x\"\ndepends_on = [\"nope\"]\n"),
              std::vector<std::string>{"7:15: depends_on names unknown target 'nope'"});
}

TEST(ProjectLoaderTest, RejectsATargetThatDependsOnItself) {
    const TempDir temp;

    EXPECT_EQ(targetProblems(temp, "[targets.build]\ncommand = \"x\"\ndepends_on = [\"build\"]\n"),
              std::vector<std::string>{"7:15: target 'build' cannot depend on itself"});
}

TEST(ProjectLoaderTest, RejectsADependencyListedTwiceAtTheSecondEntry) {
    const TempDir temp;

    const auto problems = targetProblems(temp,
                                         "[targets.a]\ncommand = \"x\"\n"
                                         "[targets.b]\ncommand = \"x\"\ndepends_on = [\"a\", \"a\"]\n");

    EXPECT_EQ(problems, std::vector<std::string>{"9:20: depends_on lists 'a' more than once"});
}

TEST(ProjectLoaderTest, ATargetWithAnInvalidNameCountsAsDeclared) {
    const TempDir temp;

    const auto problems = targetProblems(temp,
                                         "[targets.Build]\ncommand = \"x\"\n"
                                         "[targets.test]\ncommand = \"x\"\ndepends_on = [\"Build\"]\n");

    EXPECT_EQ(problems, std::vector<std::string>{
                                "5:10: invalid target name 'Build': use lowercase letters, digits, '-', '_' and ':', starting with a letter or digit"});
}

TEST(ProjectLoaderTest, ReportsATwoTargetCycleOnceAtTheFirstTargetsDependsOn) {
    const TempDir temp;

    const auto problems = targetProblems(temp,
                                         "[targets.b]\ncommand = \"x\"\ndepends_on = [\"a\"]\n"
                                         "[targets.a]\ncommand = \"x\"\ndepends_on = [\"b\"]\n");

    EXPECT_EQ(problems, std::vector<std::string>{"10:14: dependency cycle: a -> b -> a"});
}

TEST(ProjectLoaderTest, ReportsAThreeTargetCycleOnce) {
    const TempDir temp;

    const auto problems = targetProblems(temp,
                                         "[targets.a]\ncommand = \"x\"\ndepends_on = [\"c\"]\n"
                                         "[targets.b]\ncommand = \"x\"\ndepends_on = [\"a\"]\n"
                                         "[targets.c]\ncommand = \"x\"\ndepends_on = [\"b\"]\n");

    EXPECT_EQ(problems, std::vector<std::string>{"7:14: dependency cycle: a -> c -> b -> a"});
}

TEST(ProjectLoaderTest, ReportsOverlappingCyclesEachAtItsFirstTargetsDependsOn) {
    const TempDir temp;

    const auto problems = targetProblems(temp,
                                         "[targets.a]\ncommand = \"x\"\ndepends_on = [\"b\"]\n"
                                         "[targets.b]\ncommand = \"x\"\ndepends_on = [\"a\", \"c\"]\n"
                                         "[targets.c]\ncommand = \"x\"\ndepends_on = [\"b\"]\n");

    EXPECT_EQ(problems, (std::vector<std::string>{"7:14: dependency cycle: a -> b -> a", "10:14: dependency cycle: b -> c -> b"}));
}

// Collecting every problem

TEST(ProjectLoaderTest, ReportsTheBrokenBehaviourExample) {
    const TempDir temp;
    const auto file = temp.write("notch.toml",
                                 "[project]\n"
                                 "name = \"notch\"\n"
                                 "version = \"0.1.0\"\n"
                                 "description = \"Project-agnostic project manager\"\n"
                                 "\n"
                                 "[targets.build]\n"
                                 "comand = \"cmake --build build/debug\"\n"
                                 "\n"
                                 "[targets.test]\n"
                                 "description = \"Run every test\"\n"
                                 "command = \"ctest --test-dir build/debug --output-on-failure\"\n"
                                 "depends_on = [\"bulid\"]\n");

    try {
        loadProject(file);
        FAIL() << "loadProject accepted the broken example";
    } catch (const ProjectError &error) {
        std::vector<std::string> lines;
        for (const Diagnostic &diagnostic : error.diagnostics()) {
            lines.push_back(formatDiagnostic(diagnostic));
        }
        const std::string prefix = file.string();
        EXPECT_EQ(lines, (std::vector<std::string>{
                                 prefix + ":6:1: [targets.build] is missing required key 'command'",
                                 prefix + ":7:1: unknown key 'comand' in [targets.build]",
                                 prefix + ":12:15: depends_on names unknown target 'bulid'",
                         }));
    }
}

TEST(ProjectLoaderTest, ReportsThreeIndependentProblemsInLineOrder) {
    const TempDir temp;

    const auto problems = problemsIn(temp,
                                     "[targets.zeta]\n"
                                     "command = \"\"\n"
                                     "\n"
                                     "[project]\n"
                                     "name = \"Notch\"\n"
                                     "version = \"0.1.0\"\n"
                                     "[targets.alpha]\n"
                                     "command = \"x\"\n"
                                     "depends_on = [\"nope\"]\n");

    EXPECT_EQ(problems, (std::vector<std::string>{
                                "2:11: command must not be empty",
                                "5:8: invalid project name 'Notch': use lowercase letters, digits, '-' and '_', starting with a letter or digit",
                                "9:15: depends_on names unknown target 'nope'",
                        }));
}

}  // namespace
}  // namespace notch
