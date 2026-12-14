#include "notch/cli.h"

#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "notch/version.h"

namespace notch {
namespace {

struct Result {
    int exit_code;
    std::string out;
    std::string err;
};

Result runNotch(const std::vector<std::string_view> &args) {
    std::ostringstream out;
    std::ostringstream err;
    const int exit_code = run(args, out, err);

    return {exit_code, out.str(), err.str()};
}

TEST(CliTest, VersionFlagPrintsTheVersion) {
    const Result result = runNotch({"--version"});

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_EQ(result.out, "notch " + std::string(kVersion) + "\n");
    EXPECT_EQ(result.err, "");
}

TEST(CliTest, HelpFlagPrintsUsage) {
    const Result result = runNotch({"--help"});

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_TRUE(result.out.starts_with("Usage: notch"));
}

TEST(CliTest, NoArgumentsPrintsUsage) {
    const Result result = runNotch({});

    EXPECT_EQ(result.exit_code, kExitOk);
    EXPECT_TRUE(result.out.starts_with("Usage: notch"));
}

TEST(CliTest, UnknownOptionFailsWithAUsageError) {
    const Result result = runNotch({"--frobnicate"});

    EXPECT_EQ(result.exit_code, kExitUsage);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(result.err.starts_with("notch: unknown option or command '--frobnicate'"));
}

}  // namespace
}  // namespace notch
