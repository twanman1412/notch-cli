#include <filesystem>
#include <optional>
#include <system_error>

#include <gtest/gtest.h>

#include "notch/project.h"
#include "test_support.h"

namespace notch {
namespace {

TEST(DiscoveryTest, FindsTheFileInTheStartFolder) {
    const TempDir temp;
    const auto file = temp.write("notch.toml", "");

    const std::optional<std::filesystem::path> found = findProjectFile(temp.path());

    EXPECT_EQ(found, file);
}

TEST(DiscoveryTest, FindsTheFileTwoFoldersUp) {
    const TempDir temp;
    const auto file = temp.write("notch.toml", "");
    const auto start = temp.mkdir("a/b");

    const std::optional<std::filesystem::path> found = findProjectFile(start);

    EXPECT_EQ(found, file);
}

TEST(DiscoveryTest, TheChildFolderFileWinsOverTheParentFolderFile) {
    const TempDir temp;
    temp.write("notch.toml", "");
    const auto child_file = temp.write("child/notch.toml", "");

    const std::optional<std::filesystem::path> found = findProjectFile(temp.path() / "child");

    EXPECT_EQ(found, child_file);
}

TEST(DiscoveryTest, FindsTheFileNextToAGitDirectoryFromASubfolder) {
    const TempDir temp;
    const auto file = temp.write("repo/notch.toml", "");
    temp.mkdir("repo/.git");
    const auto start = temp.mkdir("repo/src");

    const std::optional<std::filesystem::path> found = findProjectFile(start);

    EXPECT_EQ(found, file);
}

TEST(DiscoveryTest, FindsTheFileNextToAGitFileFromThatFolder) {
    const TempDir temp;
    const auto file = temp.write("repo/notch.toml", "");
    temp.write("repo/.git", "gitdir: ../.git/worktrees/repo\n");

    const std::optional<std::filesystem::path> found = findProjectFile(temp.path() / "repo");

    EXPECT_EQ(found, file);
}

TEST(DiscoveryTest, StopsAtAGitDirectory) {
    const TempDir temp;
    temp.write("notch.toml", "");
    temp.mkdir("repo/.git");
    const auto start = temp.mkdir("repo/src");

    const std::optional<std::filesystem::path> found = findProjectFile(start);

    EXPECT_EQ(found, std::nullopt);
}

TEST(DiscoveryTest, StopsAtAGitFile) {
    const TempDir temp;
    temp.write("notch.toml", "");
    temp.write("repo/.git", "gitdir: ../.git/worktrees/repo\n");
    const auto start = temp.mkdir("repo/src");

    const std::optional<std::filesystem::path> found = findProjectFile(start);

    EXPECT_EQ(found, std::nullopt);
}

TEST(DiscoveryTest, SkipsAFolderNamedLikeTheProjectFile) {
    const TempDir temp;
    const auto file = temp.write("notch.toml", "");
    temp.mkdir("child/notch.toml");

    const std::optional<std::filesystem::path> found = findProjectFile(temp.path() / "child");

    EXPECT_EQ(found, file);
}

TEST(DiscoveryTest, FindsASymlinkToAProjectFile) {
    const TempDir temp;
    const auto target = temp.write("shared/real.toml", "");
    const auto start = temp.mkdir("project");
    std::error_code error;
    std::filesystem::create_symlink(target, start / "notch.toml", error);
    if (error) GTEST_SKIP() << "cannot create a symlink: " << error.message();

    const std::optional<std::filesystem::path> found = findProjectFile(start);

    EXPECT_EQ(found, start / "notch.toml");
}

TEST(DiscoveryTest, ReturnsNothingWhenNoFolderUpToTheRootHoldsTheFile) {
    const TempDir temp;
    for (auto folder = temp.path().parent_path();; folder = folder.parent_path()) {
        std::error_code error;
        if (std::filesystem::exists(folder / kProjectFileName, error)) GTEST_SKIP() << folder << " holds a notch.toml";
        if (std::filesystem::exists(folder / ".git", error)) GTEST_SKIP() << folder << " holds a .git";
        if (folder == folder.parent_path()) break;
    }

    const auto start = temp.mkdir("a/b");

    const std::optional<std::filesystem::path> found = findProjectFile(start);

    EXPECT_EQ(found, std::nullopt);
}

}  // namespace
}  // namespace notch
