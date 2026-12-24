#include "notch/process_support.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "notch/process.h"

namespace notch {
namespace {

using Entries = std::vector<std::string>;
using Env = std::map<std::string, std::string>;

const Shell kSh{ShellKind::kSh, R"(C:\Git\bin\sh.exe)"};
const Shell kCmd{ShellKind::kCmd, R"(C:\Windows\system32\cmd.exe)"};
const std::filesystem::path kGit = R"(C:\Git\cmd\git.exe)";

TEST(ProcessSupportTest, MergeWithoutOverridesKeepsTheBase) {
    const Entries base = {"HOME=/home/me", "PATH=/bin"};

    EXPECT_EQ(mergeEnvironment(base, {}, false), base);
}

TEST(ProcessSupportTest, MergeReplacesTheBaseEntryWithTheSameName) {
    const Entries base = {"HOME=/home/me", "PATH=/bin", "TERM=xterm"};

    const Entries merged = mergeEnvironment(base, Env{{"PATH", "/opt/bin"}}, false);

    EXPECT_EQ(merged, (Entries{"HOME=/home/me", "PATH=/opt/bin", "TERM=xterm"}));
}

TEST(ProcessSupportTest, MergeAppendsNewNames) {
    const Entries base = {"HOME=/home/me"};

    const Entries merged = mergeEnvironment(base, Env{{"A", "1"}, {"B", ""}}, false);

    EXPECT_EQ(merged, (Entries{"HOME=/home/me", "A=1", "B="}));
}

TEST(ProcessSupportTest, MergeIgnoringCaseReplacesAndKeepsTheOverridesSpelling) {
    const Entries base = {"Path=C:\\Windows", "TEMP=C:\\Temp"};

    const Entries merged = mergeEnvironment(base, Env{{"PATH", "C:\\bin"}}, true);

    EXPECT_EQ(merged, (Entries{"PATH=C:\\bin", "TEMP=C:\\Temp"}));
}

TEST(ProcessSupportTest, MergeIgnoringCaseReplacesEveryMatchingEntryWithOneOverride) {
    const Entries base = {"Path=C:\\a", "PATH=C:\\b", "TEMP=C:\\Temp"};

    const Entries merged = mergeEnvironment(base, Env{{"PATH", "C:\\bin"}}, true);

    EXPECT_EQ(merged, (Entries{"PATH=C:\\bin", "TEMP=C:\\Temp"}));
}

TEST(ProcessSupportTest, MergeRespectingCaseKeepsBothSpellings) {
    const Entries base = {"Path=/usr/bin"};

    const Entries merged = mergeEnvironment(base, Env{{"PATH", "/bin"}}, false);

    EXPECT_EQ(merged, (Entries{"Path=/usr/bin", "PATH=/bin"}));
}

TEST(ProcessSupportTest, MergeKeepsEntriesWithoutANameAsTheyAre) {
    const Entries base = {"=C:=C:\\", "NOEQUALS", "X=1"};

    const Entries merged = mergeEnvironment(base, Env{{"X", "2"}, {"NOEQUALS", "y"}}, true);

    EXPECT_EQ(merged, (Entries{"=C:=C:\\", "NOEQUALS", "X=2", "NOEQUALS=y"}));
}

TEST(ProcessSupportTest, ShCommandLineQuotesAnEmptyStep) {
    EXPECT_EQ(windowsCommandLine(kSh, ""), R"("C:\Git\bin\sh.exe" -c "")");
}

TEST(ProcessSupportTest, ShCommandLineKeepsAStepWithSpacesAsOneArgument) {
    EXPECT_EQ(windowsCommandLine(kSh, "echo hello world"), R"("C:\Git\bin\sh.exe" -c "echo hello world")");
}

TEST(ProcessSupportTest, ShCommandLineEscapesEmbeddedQuotes) {
    EXPECT_EQ(windowsCommandLine(kSh, R"(echo "hi")"), R"("C:\Git\bin\sh.exe" -c "echo \"hi\"")");
}

TEST(ProcessSupportTest, ShCommandLineDoublesTrailingBackslashes) {
    EXPECT_EQ(windowsCommandLine(kSh, R"(ls dir\\)"), R"("C:\Git\bin\sh.exe" -c "ls dir\\\\")");
}

TEST(ProcessSupportTest, ShCommandLineDoublesBackslashesBeforeAQuote) {
    EXPECT_EQ(windowsCommandLine(kSh, R"(a\"b)"), R"("C:\Git\bin\sh.exe" -c "a\\\"b")");
}

TEST(ProcessSupportTest, ShCommandLineKeepsOtherBackslashesSingle) {
    EXPECT_EQ(windowsCommandLine(kSh, R"(cat a\b)"), R"("C:\Git\bin\sh.exe" -c "cat a\b")");
}

TEST(ProcessSupportTest, CommandLineQuotesAProgramPathWithSpaces) {
    const Shell shell{ShellKind::kSh, R"(C:\Program Files\Git\bin\sh.exe)"};

    EXPECT_EQ(windowsCommandLine(shell, "true"), R"("C:\Program Files\Git\bin\sh.exe" -c "true")");
}

TEST(ProcessSupportTest, CmdCommandLinePassesTheStepUnchangedInsideQuotes) {
    EXPECT_EQ(windowsCommandLine(kCmd, R"(echo "a\b" & dir)"), R"("C:\Windows\system32\cmd.exe" /d /s /c "echo "a\b" & dir")");
}

TEST(ProcessSupportTest, CmdCommandLineQuotesAnEmptyStep) {
    EXPECT_EQ(windowsCommandLine(kCmd, ""), R"("C:\Windows\system32\cmd.exe" /d /s /c "")");
}

TEST(ProcessSupportTest, ProgramCommandLineWithoutArgumentsIsTheQuotedProgram) {
    const Entries args;

    EXPECT_EQ(windowsCommandLine(std::filesystem::path(R"(C:\Program Files\Git\cmd\git.exe)"), args), R"("C:\Program Files\Git\cmd\git.exe")");
}

TEST(ProcessSupportTest, ProgramCommandLineQuotesEveryArgument) {
    const Entries args = {"log", "-z"};

    EXPECT_EQ(windowsCommandLine(kGit, args), R"("C:\Git\cmd\git.exe" "log" "-z")");
}

TEST(ProcessSupportTest, ProgramCommandLineKeepsAnEmptyArgument) {
    const Entries args = {"a", "", "b"};

    EXPECT_EQ(windowsCommandLine(kGit, args), R"("C:\Git\cmd\git.exe" "a" "" "b")");
}

TEST(ProcessSupportTest, ProgramCommandLineKeepsAnArgumentWithSpacesWhole) {
    const Entries args = {"two words", " "};

    EXPECT_EQ(windowsCommandLine(kGit, args), R"("C:\Git\cmd\git.exe" "two words" " ")");
}

TEST(ProcessSupportTest, ProgramCommandLineEscapesQuotes) {
    const Entries args = {R"(say "hi")", R"(a\"b)"};

    EXPECT_EQ(windowsCommandLine(kGit, args), R"("C:\Git\cmd\git.exe" "say \"hi\"" "a\\\"b")");
}

TEST(ProcessSupportTest, ProgramCommandLineDoublesOnlyTrailingBackslashes) {
    const Entries args = {R"(C:\a b\)", R"(c\\)"};

    EXPECT_EQ(windowsCommandLine(kGit, args), R"("C:\Git\cmd\git.exe" "C:\a b\\" "c\\\\")");
}

TEST(ProcessSupportTest, ProgramCommandLineKeepsNewlines) {
    const Entries args = {"one\ntwo\r\n"};

    EXPECT_EQ(windowsCommandLine(kGit, args), "\"C:\\Git\\cmd\\git.exe\" \"one\ntwo\r\n\"");
}

}  // namespace
}  // namespace notch
