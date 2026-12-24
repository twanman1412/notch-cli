#include "notch/target_arguments.h"

#include <gtest/gtest.h>

#include "notch/process.h"

namespace notch {
namespace {

TEST(TargetArgumentsTest, NoArgumentsLeaveTheStepUnchanged) {
    EXPECT_EQ(appendArguments(ShellKind::kSh, "echo hi \n", {}), "echo hi \n");
    EXPECT_EQ(appendArguments(ShellKind::kCmd, "echo hi \n", {}), "echo hi \n");
}

}  // namespace
}  // namespace notch
