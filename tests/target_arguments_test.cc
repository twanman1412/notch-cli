#include "notch/target_arguments.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "notch/process.h"

namespace notch {
namespace {

using Arguments = std::vector<std::string>;

// What appendArguments adds to the Step "x" for one argument, without the
// space between them.
std::string quoted(ShellKind kind, const std::string &argument) {
    const std::string text = appendArguments(kind, "x", Arguments{argument});
    EXPECT_EQ(text.substr(0, 2), "x ");

    return text.substr(2);
}

TEST(TargetArgumentsTest, NoArgumentsLeaveTheStepUnchanged) {
    EXPECT_EQ(appendArguments(ShellKind::kSh, "echo hi \n", {}), "echo hi \n");
    EXPECT_EQ(appendArguments(ShellKind::kCmd, "echo hi \n", {}), "echo hi \n");
}

TEST(TargetArgumentsTest, SeveralArgumentsFollowTheStepInOrder) {
    const Arguments args{"-R", "a b", "", "--", "c"};

    EXPECT_EQ(appendArguments(ShellKind::kSh, "run it", args), "run it -R 'a b' '' -- c");
    EXPECT_EQ(appendArguments(ShellKind::kCmd, "run it", args), "run it -R \"a b\" \"\" -- c");
}

TEST(TargetArgumentsTest, ArgumentsReplaceTheTrailingWhitespaceOfTheStep) {
    for (const std::string ending : {" ", "  ", "\t", "\n", "\r\n", "\v", "\f", " \t\r\n\v\f"}) {
        const std::string step = " echo\n hi" + ending;

        EXPECT_EQ(appendArguments(ShellKind::kSh, step, Arguments{"x"}), " echo\n hi x");
        EXPECT_EQ(appendArguments(ShellKind::kCmd, step, Arguments{"x"}), " echo\n hi x");
    }
}

TEST(TargetArgumentsTest, ShLeavesArgumentsOfSafeCharactersBare) {
    for (const std::string argument : {"--a=1", "azAZ09_-./:=,@%+"}) {
        EXPECT_EQ(quoted(ShellKind::kSh, argument), argument);
    }
}

TEST(TargetArgumentsTest, ShPutsOtherArgumentsInSingleQuotes) {
    for (const std::string argument : {"", "a b", "\"", "$HOME", "*", ";", "\\", "a\nb", "a\r\nb", "a&b", "~", "#", "C:\\my dir\\", "caf\xC3\xA9"}) {
        EXPECT_EQ(quoted(ShellKind::kSh, argument), "'" + argument + "'");
    }
}

TEST(TargetArgumentsTest, ShEscapesSingleQuotes) {
    EXPECT_EQ(quoted(ShellKind::kSh, "it's"), R"('it'\''s')");
    EXPECT_EQ(quoted(ShellKind::kSh, "'"), R"(''\''')");
}

TEST(TargetArgumentsTest, CmdLeavesArgumentsOfSafeCharactersBare) {
    for (const std::string argument : {R"(C:\dir\)", R"(azAZ09_-./:@+\)"}) {
        EXPECT_EQ(quoted(ShellKind::kCmd, argument), argument);
    }
}

TEST(TargetArgumentsTest, CmdPutsOtherArgumentsInDoubleQuotes) {
    for (const std::string argument : {"", "--a=1", "a,b", "a b", "it's", "$HOME", "*", ";", "a&b", "^", "caf\xC3\xA9"}) {
        EXPECT_EQ(quoted(ShellKind::kCmd, argument), "\"" + argument + "\"");
    }
}

TEST(TargetArgumentsTest, CmdDoublesOnlyTheBackslashesBeforeTheClosingQuote) {
    EXPECT_EQ(quoted(ShellKind::kCmd, R"(C:\my dir\)"), R"("C:\my dir\\")");
    EXPECT_EQ(quoted(ShellKind::kCmd, R"(\\host\my dir\\)"), R"("\\host\my dir\\\\")");
}

TEST(TargetArgumentsTest, ShCanPassEveryArgument) {
    for (const std::string argument : {"", "a b", "it's", "\"", "%PATH%", "a\rb", "a\nb"}) {
        EXPECT_TRUE(canPassArgument(ShellKind::kSh, argument)) << argument;
    }
}

TEST(TargetArgumentsTest, CmdCannotPassQuotesPercentSignsOrLineBreaks) {
    for (const std::string argument : {"a\"b", "%", "a\rb", "a\nb"}) {
        EXPECT_FALSE(canPassArgument(ShellKind::kCmd, argument)) << argument;
    }
}

TEST(TargetArgumentsTest, CmdCanPassEveryOtherArgument) {
    for (const std::string argument : {"", "--a=1", "a b", "a&b", "it's", "a\tb", R"(C:\my dir\)", "caf\xC3\xA9"}) {
        EXPECT_TRUE(canPassArgument(ShellKind::kCmd, argument)) << argument;
    }
}

}  // namespace
}  // namespace notch
