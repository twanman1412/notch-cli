#include "notch/project.h"

#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace notch {
namespace {

std::vector<std::string> messagesOf(const ProjectError &error) {
    std::vector<std::string> messages;
    for (const Diagnostic &diagnostic : error.diagnostics()) {
        messages.push_back(diagnostic.message);
    }

    return messages;
}

TEST(ProjectTest, FormatDiagnosticWithAPositionNamesFileLineAndColumn) {
    const Diagnostic diagnostic{"/p/notch.toml", 12, 15, "depends_on names unknown target 'bulid'"};

    EXPECT_EQ(formatDiagnostic(diagnostic), "/p/notch.toml:12:15: depends_on names unknown target 'bulid'");
}

TEST(ProjectTest, FormatDiagnosticWithoutAPositionNamesOnlyTheFile) {
    const Diagnostic diagnostic{"/p/notch.toml", 0, 0, "missing required table [project]"};

    EXPECT_EQ(formatDiagnostic(diagnostic), "/p/notch.toml: missing required table [project]");
}

TEST(ProjectTest, FormatDiagnosticWithoutAFileIsPrefixedWithNotch) {
    const Diagnostic diagnostic{"", 0, 0, "cannot read missing.toml: No such file or directory"};

    EXPECT_EQ(formatDiagnostic(diagnostic), "notch: cannot read missing.toml: No such file or directory");
}

TEST(ProjectTest, ProjectErrorSortsDiagnosticsByLineThenColumn) {
    const ProjectError error({
            {"f", 9, 1, "c"},
            {"f", 2, 7, "b"},
            {"f", 2, 3, "a"},
            {"f", 0, 0, "first"},
    });

    EXPECT_EQ(messagesOf(error), (std::vector<std::string>{"first", "a", "b", "c"}));
}

TEST(ProjectTest, ProjectErrorKeepsTheGivenOrderAtTheSamePosition) {
    const ProjectError error({
            {"f", 4, 2, "one"},
            {"f", 1, 1, "zero"},
            {"f", 4, 2, "two"},
            {"f", 4, 2, "three"},
    });

    EXPECT_EQ(messagesOf(error), (std::vector<std::string>{"zero", "one", "two", "three"}));
}

TEST(ProjectTest, ProjectErrorWhatIsTheFirstSortedDiagnostic) {
    const ProjectError error({
            {"/p/notch.toml", 7, 1, "unknown key 'comand' in [targets.build]"},
            {"/p/notch.toml", 6, 1, "[targets.build] is missing required key 'command'"},
    });

    EXPECT_STREQ(error.what(), "/p/notch.toml:6:1: [targets.build] is missing required key 'command'");
}

TEST(ProjectTest, ProjectErrorWithNoDiagnosticsThrowsInvalidArgument) {
    EXPECT_THROW(ProjectError(std::vector<Diagnostic>{}), std::invalid_argument);
}

}  // namespace
}  // namespace notch
