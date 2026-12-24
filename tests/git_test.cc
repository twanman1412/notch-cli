#include "notch/git.h"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "git_test_support.h"
#include "test_support.h"

namespace notch {
namespace {

// The GitError that action throws, or one with the message "no GitError".
GitError gitErrorOf(const std::function<void()> &action) {
    try {
        action();
    } catch (const GitError &error) {
        return error;
    }

    return GitError("no GitError");
}

// The message of the GitError that action throws, or "no GitError".
std::string errorOf(const std::function<void()> &action) {
    return gitErrorOf(action).what();
}

std::vector<std::string> messagesOf(const std::vector<Commit> &commits) {
    std::vector<std::string> messages;
    for (const Commit &commit : commits) {
        messages.push_back(commit.message);
    }

    return messages;
}

using Messages = std::vector<std::string>;

TEST(GitTest, FindGitReturnsAnAbsolutePath) {
    const std::filesystem::path git = findGit();

    EXPECT_TRUE(git.is_absolute());
    EXPECT_EQ(git.stem(), std::filesystem::path("git"));
}

TEST(GitTest, FindGitWithoutGitOnThePathThrows) {
    const TempDir empty;
    const ScopedEnvironmentVariable path("PATH", empty.path().string());

    EXPECT_EQ(errorOf([] { findGit(); }), "git not found on PATH");
}

TEST(GitTest, RequireWorkTreeAcceptsTheTopFolderAndASubfolder) {
    const TestRepository repository;
    const std::filesystem::path subfolder = repository.dir().mkdir("app/deep");

    EXPECT_NO_THROW(requireWorkTree(findGit(), repository.dir().path()));
    EXPECT_NO_THROW(requireWorkTree(findGit(), subfolder));
}

TEST(GitTest, RequireWorkTreeOutsideARepositoryThrows) {
    const TestRepository isolated_configuration;
    const TempDir outside;

    EXPECT_EQ(errorOf([&] { requireWorkTree(findGit(), outside.path()); }),
              outside.path().string() + " is not in a git repository");
}

TEST(GitTest, RequireWorkTreeInABareRepositoryThrows) {
    const TestRepository repository;
    const TempDir bare;
    repository.git({"init", "--quiet", "--bare", bare.path().string()});

    EXPECT_EQ(errorOf([&] { requireWorkTree(findGit(), bare.path()); }),
              bare.path().string() + " is not in a git repository");
}

TEST(GitTest, RequireWorkTreeInsideTheGitFolderThrows) {
    const TestRepository repository;
    const std::filesystem::path git_folder = repository.dir().path() / ".git";

    EXPECT_EQ(errorOf([&] { requireWorkTree(findGit(), git_folder); }),
              git_folder.string() + " is not in a git repository");
}

TEST(GitTest, RequireWorkTreeWithACorruptGitFileKeepsGitsReason) {
    const TestRepository isolated_configuration;
    const TempDir dir;
    dir.write(".git", "garbage\n");
    const std::filesystem::path subfolder = dir.mkdir("app");

    for (const std::filesystem::path &root : {dir.path(), subfolder}) {
        const std::string error = errorOf([&] { requireWorkTree(findGit(), root); });

        EXPECT_TRUE(error.starts_with("git rev-parse failed: fatal: ")) << error;
        EXPECT_EQ(error.find_first_of("\r\n"), std::string::npos) << error;
    }
}

TEST(GitTest, RequireWorkTreeWithACorruptGitFolderKeepsGitsReason) {
    const TestRepository isolated_configuration;
    const TempDir dir;
    dir.mkdir(".git");

    const std::string error = errorOf([&] { requireWorkTree(findGit(), dir.path()); });

    EXPECT_TRUE(error.starts_with("git rev-parse failed: fatal: ")) << error;
}

TEST(GitTest, AGitThatCannotStartIsAGitError) {
    const TempDir dir;
    const std::filesystem::path missing = dir.path() / "missing";
    const std::string prefix = "git rev-parse failed: ";

    const std::string error = errorOf([&] { requireWorkTree(missing, dir.path()); });

    EXPECT_TRUE(error.starts_with(prefix)) << error;
    EXPECT_GT(error.size(), prefix.size());
}

#ifndef _WIN32
TEST(GitTest, AFailureWithoutStderrNamesTheExitCode) {
    const TempDir dir;
    const std::filesystem::path silent = dir.write("git", "#!/bin/sh\nexit 3\n");
    std::filesystem::permissions(silent, std::filesystem::perms::owner_all);

    EXPECT_EQ(errorOf([&] { requireCommits(silent, dir.path()); }), "git rev-parse failed: exit code 3");
}
#endif

TEST(GitTest, RequireCommitsAcceptsARepositoryWithACommit) {
    const TestRepository repository;
    repository.commit("feat: a");

    EXPECT_NO_THROW(requireCommits(findGit(), repository.dir().path()));
}

TEST(GitTest, RequireCommitsWithoutCommitsThrows) {
    const TestRepository repository;

    EXPECT_EQ(errorOf([&] { requireCommits(findGit(), repository.dir().path()); }), "the repository has no commits");
}

TEST(GitTest, RequireCommitsWithACorruptGitFileKeepsGitsReason) {
    const TestRepository isolated_configuration;
    const TempDir dir;
    dir.write(".git", "garbage\n");

    const std::string error = errorOf([&] { requireCommits(findGit(), dir.path()); });

    EXPECT_TRUE(error.starts_with("git rev-parse failed: fatal: ")) << error;
}

TEST(GitTest, LightweightAndAnnotatedTagsNameACommit) {
    const TestRepository repository;
    repository.commit("feat: a");
    repository.tag("v1.0.0");
    repository.git({"tag", "--no-sign", "-a", "-m", "release", "v2.0.0"});

    EXPECT_TRUE(tagNamesCommit(findGit(), repository.dir().path(), "v1.0.0"));
    EXPECT_TRUE(tagNamesCommit(findGit(), repository.dir().path(), "v2.0.0"));
}

TEST(GitTest, AMissingTagDoesNotNameACommit) {
    const TestRepository repository;
    repository.commit("feat: a");
    repository.tag("v0.0.9");

    EXPECT_FALSE(tagNamesCommit(findGit(), repository.dir().path(), "v0.1.0"));
}

TEST(GitTest, ABranchWithTheTagsNameDoesNotNameACommit) {
    const TestRepository repository;
    repository.commit("feat: a");
    repository.git({"branch", "v1.0.0"});

    EXPECT_FALSE(tagNamesCommit(findGit(), repository.dir().path(), "v1.0.0"));
}

TEST(GitTest, ATagOnATreeDoesNotNameACommit) {
    const TestRepository repository;
    repository.commit("feat: a");
    repository.git({"tag", "--no-sign", "v1.0.0", "HEAD^{tree}"});

    EXPECT_FALSE(tagNamesCommit(findGit(), repository.dir().path(), "v1.0.0"));
}

TEST(GitTest, TagNamesCommitWithACorruptGitFileThrows) {
    const TestRepository isolated_configuration;
    const TempDir dir;
    dir.write(".git", "garbage\n");

    const std::string error = errorOf([&] { tagNamesCommit(findGit(), dir.path(), "v1.0.0"); });

    EXPECT_TRUE(error.starts_with("git rev-parse failed: fatal: ")) << error;
}

TEST(GitTest, CommitsSinceNothingListsEveryCommitNewestFirst) {
    const TestRepository repository;
    const std::string first = repository.commit("feat: a");
    const std::string second = repository.commit("fix: b");
    const std::string third = repository.commit("docs: c");

    const std::vector<Commit> commits = commitsSince(findGit(), repository.dir().path(), std::nullopt);

    ASSERT_EQ(commits.size(), 3u);
    EXPECT_EQ(commits[0].hash, third);
    EXPECT_EQ(commits[1].hash, second);
    EXPECT_EQ(commits[2].hash, first);
    EXPECT_EQ(messagesOf(commits), (Messages{"docs: c", "fix: b", "feat: a"}));
}

TEST(GitTest, CommitsSinceATagLeavesOutTheTaggedCommitAndOlder) {
    const TestRepository repository;
    repository.commit("feat!: x");
    repository.commit("feat: tagged");
    repository.tag("v0.1.0");
    repository.commit("fix: y");

    const std::vector<Commit> commits = commitsSince(findGit(), repository.dir().path(), "v0.1.0");

    EXPECT_EQ(messagesOf(commits), Messages{"fix: y"});
}

TEST(GitTest, CommitsSinceATagOnHeadIsEmpty) {
    const TestRepository repository;
    repository.commit("feat: a");
    repository.tag("v0.1.0");

    EXPECT_TRUE(commitsSince(findGit(), repository.dir().path(), "v0.1.0").empty());
}

TEST(GitTest, CommitsSinceUsesTheTagWhenABranchHasItsName) {
    const TestRepository repository;
    repository.commit("feat: a");
    repository.tag("v0.1.0");
    repository.commit("fix: b");
    repository.git({"branch", "v0.1.0"});

    const std::vector<Commit> commits = commitsSince(findGit(), repository.dir().path(), "v0.1.0");

    EXPECT_EQ(messagesOf(commits), Messages{"fix: b"});
}

TEST(GitTest, MessagesAreKeptWhole) {
    const TestRepository repository;
    const std::string multi_line = "feat: a\n\nbody line\nsecond line\n\nBREAKING CHANGE: b\nRefs #1\n";
    const std::string non_ascii = "fix: caf\xC3\xA9 \xF0\x9F\x98\x80";
    repository.commit(multi_line);
    repository.commit("");
    repository.commit(non_ascii);

    const std::vector<Commit> commits = commitsSince(findGit(), repository.dir().path(), std::nullopt);

    EXPECT_EQ(messagesOf(commits), (Messages{non_ascii, "", multi_line}));
}

TEST(GitTest, MessagesAreUtf8WhateverTheConfiguredEncodings) {
    const TestRepository repository;
    repository.git({"config", "i18n.commitEncoding", "ISO-8859-1"});
    repository.git({"config", "i18n.logOutputEncoding", "ISO-8859-1"});
    repository.commit("fix: caf\xE9");

    const std::vector<Commit> commits = commitsSince(findGit(), repository.dir().path(), std::nullopt);

    EXPECT_EQ(messagesOf(commits), Messages{"fix: caf\xC3\xA9"});
}

TEST(GitTest, OnlyCommitsThatChangeTheProjectRootCount) {
    const TestRepository repository;
    repository.commit("fix: in app", "app/y");
    repository.commit("feat: in lib", "lib/x");

    const std::vector<Commit> commits = commitsSince(findGit(), repository.dir().path() / "app", std::nullopt);

    EXPECT_EQ(messagesOf(commits), Messages{"fix: in app"});
}

TEST(GitTest, NoCommitCountsWhenOnlyOtherFoldersChanged) {
    const TestRepository repository;
    repository.commit("feat: in lib", "lib/x");
    const std::filesystem::path app = repository.dir().mkdir("app");

    EXPECT_TRUE(commitsSince(findGit(), app, std::nullopt).empty());
}

TEST(GitTest, AMergedBranchCountsWhenTheOtherSideHadItsChange) {
    const TestRepository repository;
    repository.commit("chore: base");
    repository.tag("v0.1.0");
    repository.git({"switch", "--quiet", "-c", "side"});
    repository.commit("feat: on side", "same.txt");
    repository.git({"switch", "--quiet", "main"});
    repository.commit("fix: on main", "same.txt");
    repository.git({"merge", "--quiet", "--no-ff", "-m", "Merge branch 'side'", "side"});

    const Messages messages = messagesOf(commitsSince(findGit(), repository.dir().path(), "v0.1.0"));

    EXPECT_EQ(std::count(messages.begin(), messages.end(), "feat: on side"), 1);
    EXPECT_EQ(std::count(messages.begin(), messages.end(), "fix: on main"), 1);
}

TEST(GitTest, OnlyTheSquashCommitOfASquashMergeCounts) {
    const TestRepository repository;
    repository.commit("chore: base");
    repository.tag("v0.1.0");
    repository.git({"switch", "--quiet", "-c", "side"});
    repository.commit("feat: one", "side.txt");
    repository.commit("feat: two", "side.txt");
    repository.git({"switch", "--quiet", "main"});
    repository.git({"merge", "--quiet", "--squash", "side"});
    repository.commit("fix: squashed");

    const std::vector<Commit> commits = commitsSince(findGit(), repository.dir().path(), "v0.1.0");

    EXPECT_EQ(messagesOf(commits), Messages{"fix: squashed"});
}

TEST(GitTest, ALinkedWorktreeHasItsOwnHead) {
    const TestRepository repository;
    repository.commit("feat: a");
    repository.tag("v0.1.0");
    const TempDir parent;
    const std::filesystem::path worktree = parent.path() / "linked";
    repository.git({"worktree", "add", "--quiet", "-b", "linked", worktree.string()});
    repository.commit("fix: only on main");

    EXPECT_NO_THROW(requireWorkTree(findGit(), worktree));
    EXPECT_NO_THROW(requireCommits(findGit(), worktree));
    EXPECT_TRUE(tagNamesCommit(findGit(), worktree, "v0.1.0"));
    EXPECT_EQ(messagesOf(commitsSince(findGit(), worktree, std::nullopt)), Messages{"feat: a"});
}

TEST(GitTest, LogFollowInTheConfigurationDoesNotHideMergeCommits) {
    const TestRepository repository;
    repository.commit("chore: base");
    repository.git({"switch", "--quiet", "-c", "side"});
    repository.commit("fix: on side", "side.txt");
    repository.git({"switch", "--quiet", "main"});
    repository.git({"merge", "--quiet", "--no-ff", "-m", "feat: merge side", "side"});
    repository.git({"config", "log.follow", "true"});

    const Messages messages = messagesOf(commitsSince(findGit(), repository.dir().path(), std::nullopt));

    EXPECT_EQ(std::count(messages.begin(), messages.end(), "feat: merge side\n"), 1);
}

TEST(GitTest, LogShowSignatureInTheConfigurationChangesNothing) {
    const TestRepository repository;
    repository.commit("feat: a");
    std::string tree = repository.git({"rev-parse", "HEAD^{tree}"});
    tree.resize(40);
    // An SSH signature, which git reports on without any other program.
    const TempDir files;
    const std::filesystem::path signed_commit = files.write(
            "commit", "tree " + tree +
                              "\nauthor Test <test@example.com> 1700000000 +0000"
                              "\ncommitter Test <test@example.com> 1700000000 +0000"
                              "\ngpgsig -----BEGIN SSH SIGNATURE-----\n AAAA\n -----END SSH SIGNATURE-----"
                              "\n\nfix: signed\n");
    std::string hash = repository.git({"hash-object", "-t", "commit", "-w", signed_commit.string()});
    hash.resize(40);
    repository.git({"reset", "--quiet", "--hard", hash});
    repository.git({"config", "log.showSignature", "true"});

    const std::vector<Commit> commits = commitsSince(findGit(), repository.dir().path(), std::nullopt);

    ASSERT_EQ(commits.size(), 1u);
    EXPECT_EQ(commits[0].hash, hash);
    EXPECT_EQ(commits[0].message, "fix: signed\n");
}

TEST(GitTest, AFailingGitLogKeepsGitsReason) {
    const TestRepository repository;

    const std::string error = errorOf([&] { commitsSince(findGit(), repository.dir().path(), std::nullopt); });

    EXPECT_TRUE(error.starts_with("git log failed: fatal: ")) << error;
}

TEST(GitTest, AFullRepositoryIsNotAShallowClone) {
    const TestRepository repository;
    repository.commit("feat: a", "app/file.txt");

    EXPECT_FALSE(isShallowClone(findGit(), repository.dir().path()));
    EXPECT_FALSE(isShallowClone(findGit(), repository.dir().path() / "app"));
}

TEST(GitTest, ACloneWithDepthIsShallowUntilTheHistoryIsFetched) {
    const TestRepository repository;
    repository.commit("feat: a", "app/file.txt");
    repository.commit("fix: b", "app/file.txt");
    const TempDir parent;
    const std::filesystem::path clone = parent.path() / "clone";
    repository.shallowCloneTo(clone);

    EXPECT_TRUE(isShallowClone(findGit(), clone));
    EXPECT_TRUE(isShallowClone(findGit(), clone / "app"));

    repository.git({"-C", clone.string(), "fetch", "--quiet", "--unshallow", "--tags"});

    EXPECT_FALSE(isShallowClone(findGit(), clone));
}

TEST(GitTest, HeadIsOnABranchUntilItIsDetached) {
    const TestRepository repository;
    repository.commit("feat: a", "app/file.txt");
    const std::filesystem::path app = repository.dir().path() / "app";

    EXPECT_TRUE(headIsOnBranch(findGit(), repository.dir().path()));
    EXPECT_TRUE(headIsOnBranch(findGit(), app));

    repository.git({"switch", "--quiet", "--detach"});

    EXPECT_FALSE(headIsOnBranch(findGit(), repository.dir().path()));
    EXPECT_FALSE(headIsOnBranch(findGit(), app));
}

TEST(GitTest, ACleanWorkTreeHasNoUncommittedChanges) {
    const TestRepository repository;
    repository.commit("feat: a");

    EXPECT_FALSE(hasUncommittedChanges(findGit(), repository.dir().path()));
}

TEST(GitTest, UntrackedFilesAreNotUncommittedChanges) {
    const TestRepository repository;
    repository.commit("feat: a");
    repository.git({"config", "status.showUntrackedFiles", "all"});
    repository.dir().write("untracked.txt", "new\n");

    EXPECT_FALSE(hasUncommittedChanges(findGit(), repository.dir().path()));
}

TEST(GitTest, AnUnstagedChangeIsAnUncommittedChange) {
    const TestRepository repository;
    repository.commit("feat: a");
    repository.dir().write("file.txt", "other\n");

    EXPECT_TRUE(hasUncommittedChanges(findGit(), repository.dir().path()));
}

TEST(GitTest, AStagedChangeIsAnUncommittedChange) {
    const TestRepository repository;
    repository.commit("feat: a");
    repository.dir().write("file.txt", "other\n");
    repository.git({"add", "file.txt"});

    EXPECT_TRUE(hasUncommittedChanges(findGit(), repository.dir().path()));
}

TEST(GitTest, AStagedNewFileIsAnUncommittedChange) {
    const TestRepository repository;
    repository.commit("feat: a");
    repository.dir().write("new.txt", "new\n");
    repository.git({"add", "new.txt"});

    EXPECT_TRUE(hasUncommittedChanges(findGit(), repository.dir().path()));
}

TEST(GitTest, ADeletedTrackedFileIsAnUncommittedChange) {
    const TestRepository repository;
    repository.commit("feat: a");
    std::filesystem::remove(repository.dir().path() / "file.txt");

    EXPECT_TRUE(hasUncommittedChanges(findGit(), repository.dir().path()));
}

TEST(GitTest, AChangeOutsideTheProjectRootIsAnUncommittedChange) {
    const TestRepository repository;
    repository.commit("feat: in app", "app/file.txt");
    repository.commit("feat: in lib", "lib/file.txt");
    repository.dir().write("lib/file.txt", "other\n");

    EXPECT_TRUE(hasUncommittedChanges(findGit(), repository.dir().path() / "app"));
}

TEST(GitTest, ATagExistsWhateverItPointsAt) {
    const TestRepository repository;
    repository.commit("feat: a", "app/file.txt");
    repository.tag("v1.0.0");
    repository.git({"tag", "--no-sign", "-a", "-m", "release", "v2.0.0"});
    repository.git({"tag", "--no-sign", "v3.0.0", "HEAD^{tree}"});

    EXPECT_TRUE(tagExists(findGit(), repository.dir().path(), "v1.0.0"));
    EXPECT_TRUE(tagExists(findGit(), repository.dir().path(), "v2.0.0"));
    EXPECT_TRUE(tagExists(findGit(), repository.dir().path(), "v3.0.0"));
    EXPECT_TRUE(tagExists(findGit(), repository.dir().path() / "app", "v1.0.0"));
}

TEST(GitTest, AMissingTagDoesNotExist) {
    const TestRepository repository;
    repository.commit("feat: a");
    repository.tag("v1.0.0-rc.1");

    EXPECT_FALSE(tagExists(findGit(), repository.dir().path(), "v1.0.0"));
}

TEST(GitTest, ABranchWithTheTagsNameIsNotATag) {
    const TestRepository repository;
    repository.commit("feat: a");
    repository.git({"branch", "v1.0.0"});

    EXPECT_FALSE(tagExists(findGit(), repository.dir().path(), "v1.0.0"));
}

TEST(GitTest, ReleaseChecksWithACorruptGitFileKeepGitsReason) {
    const TestRepository isolated_configuration;
    const TempDir dir;
    dir.write(".git", "garbage\n");
    const std::filesystem::path git = findGit();

    const std::string shallow = errorOf([&] { isShallowClone(git, dir.path()); });
    const std::string branch = errorOf([&] { headIsOnBranch(git, dir.path()); });
    const std::string changes = errorOf([&] { hasUncommittedChanges(git, dir.path()); });
    const std::string tag = errorOf([&] { tagExists(git, dir.path(), "v1.0.0"); });

    EXPECT_TRUE(shallow.starts_with("git rev-parse failed: fatal: ")) << shallow;
    EXPECT_TRUE(branch.starts_with("git symbolic-ref failed: fatal: ")) << branch;
    EXPECT_TRUE(changes.starts_with("git status failed: fatal: ")) << changes;
    EXPECT_TRUE(tag.starts_with("git show-ref failed: fatal: ")) << tag;
}

TEST(GitTest, CommitFilesCommitsTrackedAndUntrackedFiles) {
    const TestRepository repository;
    const std::string before = repository.commit("feat: a", "app/notch.toml");
    const std::filesystem::path root = repository.dir().path() / "app";
    const std::vector<std::filesystem::path> files = {
            repository.dir().write("app/notch.toml", "new\n"),
            repository.dir().write("app/CHANGELOG.md", "log\n"),
    };

    const std::string hash = commitFiles(findGit(), root, files, "chore(release): v0.2.0");

    EXPECT_EQ(repository.git({"rev-parse", "main"}), hash + "\n");
    EXPECT_EQ(repository.git({"rev-parse", "main^"}), before + "\n");
    EXPECT_EQ(repository.git({"log", "-1", "--format=%B"}), "chore(release): v0.2.0\n\n");
    EXPECT_EQ(repository.git({"diff", "--name-status", "HEAD^", "HEAD"}), "A\tapp/CHANGELOG.md\nM\tapp/notch.toml\n");
    EXPECT_EQ(repository.git({"show", "HEAD:app/notch.toml"}), "new\n");
    EXPECT_EQ(repository.git({"status", "--porcelain"}), "");
}

TEST(GitTest, CommitFilesLeavesOtherChangesOut) {
    const TestRepository repository;
    repository.commit("feat: a", "notch.toml");
    repository.commit("feat: b", "staged.txt");
    repository.dir().write("staged.txt", "other\n");
    repository.git({"add", "staged.txt"});
    repository.dir().write("untracked.txt", "new\n");
    const std::vector<std::filesystem::path> files = {repository.dir().write("notch.toml", "new\n")};

    commitFiles(findGit(), repository.dir().path(), files, "chore(release): v0.2.0");

    EXPECT_EQ(repository.git({"diff", "--name-only", "HEAD^", "HEAD"}), "notch.toml\n");
    EXPECT_EQ(repository.git({"status", "--porcelain"}), "M  staged.txt\n?? untracked.txt\n");
}

TEST(GitTest, CommitFilesTakesANonAsciiPath) {
    const TestRepository repository;
    repository.commit("feat: a");
    const std::vector<std::filesystem::path> files = {
            repository.dir().write(std::filesystem::path(u8"caf\u00e9.toml"), "new\n")};

    commitFiles(findGit(), repository.dir().path(), files, "chore(release): v0.2.0");

    EXPECT_EQ(repository.git({"status", "--porcelain"}), "");
}

#ifndef _WIN32
// Windows doesn't allow "*" in a file name.
TEST(GitTest, CommitFilesAndRestoreIndexEntryTakePathsLiterally) {
    const TestRepository repository;
    repository.commit("feat: a", "xa");
    repository.dir().write("xa", "other\n");
    const std::filesystem::path file = repository.dir().write("[x]*", "new\n");
    const std::vector<std::filesystem::path> files = {file};

    commitFiles(findGit(), repository.dir().path(), files, "chore(release): v0.2.0");

    EXPECT_EQ(repository.git({"diff", "--name-only", "HEAD^", "HEAD"}), "[x]*\n");

    repository.dir().write("[x]*", "newer\n");
    repository.git({"add", "--all"});
    restoreIndexEntry(findGit(), repository.dir().path(), file);

    EXPECT_EQ(repository.git({"diff", "--cached", "--name-only"}), "xa\n");
}
#endif

TEST(GitTest, CommitFilesWithAnIgnoredFileFailsInGitAdd) {
    const TestRepository repository;
    repository.dir().write(".gitignore", "CHANGELOG.md\n");
    repository.commit("feat: a", ".gitignore");
    const std::string head = repository.git({"rev-parse", "HEAD"});
    const std::vector<std::filesystem::path> files = {repository.dir().write("CHANGELOG.md", "log\n")};

    const GitError error = gitErrorOf([&] {
        commitFiles(findGit(), repository.dir().path(), files, "chore(release): v0.2.0");
    });

    EXPECT_STREQ(error.what(), "git add failed: exit code 1");
    EXPECT_NE(error.output().find("CHANGELOG.md\n"), std::string::npos) << error.output();
    EXPECT_EQ(repository.git({"rev-parse", "HEAD"}), head);
}

TEST(GitTest, CommitFilesWithAFileOutsideTheRepositoryFailsInGitAdd) {
    const TestRepository repository;
    repository.commit("feat: a");
    const TempDir outside;
    const std::vector<std::filesystem::path> files = {outside.write("CHANGELOG.md", "log\n")};
    const std::string before = repository.state();

    const GitError error = gitErrorOf([&] {
        commitFiles(findGit(), repository.dir().path(), files, "chore(release): v0.2.0");
    });

    EXPECT_STREQ(error.what(), "git add failed: exit code 128");
    EXPECT_TRUE(error.output().starts_with("fatal: ")) << error.output();
    EXPECT_EQ(repository.state(), before);
}

TEST(GitTest, AHookThatRejectsTheCommitIsAGitErrorWithItsWholeOutput) {
    const TestRepository repository;
    const std::string head = repository.commit("feat: a", "notch.toml");
    repository.addHook("pre-commit", "echo 'first line' >&2\necho 'second line' >&2\nexit 1\n");
    const std::vector<std::filesystem::path> files = {repository.dir().write("notch.toml", "new\n")};

    const GitError error = gitErrorOf([&] {
        commitFiles(findGit(), repository.dir().path(), files, "chore(release): v0.2.0");
    });

    EXPECT_STREQ(error.what(), "git commit failed: exit code 1");
    EXPECT_EQ(error.output(), "first line\nsecond line\n");
    EXPECT_EQ(repository.git({"rev-parse", "HEAD"}), head + "\n");
}

TEST(GitTest, AHookCanStillUsePatterns) {
    const TestRepository repository;
    repository.commit("feat: a", "notch.toml");
    repository.addHook("pre-commit", "git diff --cached --name-only -- '*.toml' >&2\nexit 1\n");
    const std::vector<std::filesystem::path> files = {repository.dir().write("notch.toml", "new\n")};

    const GitError error = gitErrorOf([&] {
        commitFiles(findGit(), repository.dir().path(), files, "chore(release): v0.2.0");
    });

    EXPECT_EQ(error.output(), "notch.toml\n");
}

TEST(GitTest, CommitFilesWithAGitThatCannotStartGivesTheReason) {
    const TempDir dir;
    const std::vector<std::filesystem::path> files = {dir.write("notch.toml", "new\n")};
    const std::string prefix = "git add failed: ";

    const GitError error = gitErrorOf([&] { commitFiles(dir.path() / "missing", dir.path(), files, "message"); });

    EXPECT_TRUE(std::string_view(error.what()).starts_with(prefix)) << error.what();
    EXPECT_GT(std::string_view(error.what()).size(), prefix.size());
    EXPECT_EQ(error.output(), "");
}

TEST(GitTest, RestoreIndexEntryPutsATrackedFileBackToHead) {
    const TestRepository repository;
    repository.commit("feat: a", "app/notch.toml");
    const std::string before = repository.state();
    const std::filesystem::path file = repository.dir().write("app/notch.toml", "new\n");
    repository.git({"add", "app/notch.toml"});

    restoreIndexEntry(findGit(), repository.dir().path() / "app", file);

    EXPECT_EQ(repository.state(), before);
    EXPECT_EQ(repository.git({"status", "--porcelain"}), " M app/notch.toml\n");
}

TEST(GitTest, RestoreIndexEntryRemovesANewFileFromTheIndexOnly) {
    const TestRepository repository;
    repository.commit("feat: a");
    const std::string before = repository.state();
    const std::filesystem::path file = repository.dir().write("CHANGELOG.md", "log\n");
    repository.git({"add", "CHANGELOG.md"});

    restoreIndexEntry(findGit(), repository.dir().path(), file);

    EXPECT_EQ(repository.state(), before);
    EXPECT_TRUE(std::filesystem::exists(file));
}

TEST(GitTest, RestoreIndexEntryRemovesTheEntryOfAFileThatIsGone) {
    const TestRepository repository;
    repository.commit("feat: a");
    const std::string before = repository.state();
    const std::filesystem::path file = repository.dir().write("CHANGELOG.md", "log\n");
    repository.git({"add", "CHANGELOG.md"});
    std::filesystem::remove(file);

    restoreIndexEntry(findGit(), repository.dir().path(), file);

    EXPECT_EQ(repository.state(), before);
}

TEST(GitTest, RestoreIndexEntryLeavesOtherEntriesAlone) {
    const TestRepository repository;
    repository.commit("feat: a", "notch.toml");
    const std::filesystem::path file = repository.dir().write("notch.toml", "new\n");
    repository.dir().write("other.txt", "other\n");
    repository.git({"add", "--all"});

    restoreIndexEntry(findGit(), repository.dir().path(), file);

    EXPECT_EQ(repository.git({"diff", "--cached", "--name-only"}), "other.txt\n");
}

TEST(GitTest, RestoreIndexEntryIgnoresAFileGitDoesNotKnow) {
    const TestRepository repository;
    repository.commit("feat: a");
    const std::filesystem::path file = repository.dir().write("CHANGELOG.md", "log\n");
    const std::string before = repository.state();

    EXPECT_NO_THROW(restoreIndexEntry(findGit(), repository.dir().path(), file));

    EXPECT_EQ(repository.state(), before);
}

TEST(GitTest, RestoreIndexEntryIgnoresAFileOutsideTheWorkTree) {
    const TestRepository repository;
    repository.commit("feat: a");
    const TempDir outside;
    const std::filesystem::path file = outside.write("CHANGELOG.md", "log\n");
    // Its path starts with the work tree's path, but it isn't inside it.
    std::filesystem::path sibling = repository.dir().path();
    sibling += "-sibling.md";
    const std::string before = repository.state();

    EXPECT_NO_THROW(restoreIndexEntry(findGit(), repository.dir().path(), file));
    EXPECT_NO_THROW(restoreIndexEntry(findGit(), repository.dir().path(), sibling));

    EXPECT_EQ(repository.state(), before);
}

TEST(GitTest, RestoreIndexEntryKeepsGitsReasonWhenTheIndexIsLocked) {
    const TestRepository repository;
    repository.commit("feat: a", "notch.toml");
    repository.dir().write(".git/index.lock", "");

    const std::string error = errorOf([&] {
        restoreIndexEntry(findGit(), repository.dir().path(), repository.dir().path() / "notch.toml");
    });

    EXPECT_TRUE(error.starts_with("git reset failed: ")) << error;
}

TEST(GitTest, CreateTagPutsAnAnnotatedTagOnTheCommit) {
    const TestRepository repository;
    const std::string tagged = repository.commit("feat: a");
    const std::string head = repository.commit("fix: b");

    createTag(findGit(), repository.dir().path(), "v0.2.0", "v0.2.0", tagged);

    EXPECT_EQ(repository.git({"cat-file", "-t", "refs/tags/v0.2.0"}), "tag\n");
    EXPECT_EQ(repository.git({"rev-parse", "refs/tags/v0.2.0^{commit}"}), tagged + "\n");
    EXPECT_EQ(repository.git({"for-each-ref", "--format=%(contents)", "refs/tags/v0.2.0"}), "v0.2.0\n\n");
    EXPECT_EQ(repository.git({"rev-parse", "HEAD"}), head + "\n");
}

TEST(GitTest, CreateTagLeavesAnExistingTagAlone) {
    const TestRepository repository;
    repository.commit("feat: a");
    repository.tag("v0.2.0");
    const std::string head = repository.commit("fix: b");
    const std::string before = repository.state();

    const GitError error = gitErrorOf([&] {
        createTag(findGit(), repository.dir().path(), "v0.2.0", "v0.2.0", head);
    });

    EXPECT_STREQ(error.what(), "git tag failed: exit code 128");
    EXPECT_TRUE(error.output().starts_with("fatal: ")) << error.output();
    EXPECT_EQ(repository.state(), before);
}

TEST(GitTest, ATagThatCannotBeSignedIsAGitErrorWithItsWholeOutput) {
    const TestRepository repository;
    const std::string head = repository.commit("feat: a");
    const std::string missing = (repository.dir().path() / "missing-gpg").generic_string();
    repository.git({"config", "tag.gpgSign", "true"});
    repository.git({"config", "gpg.program", missing});
    const std::string before = repository.state();

    const GitError error = gitErrorOf([&] {
        createTag(findGit(), repository.dir().path(), "v0.2.0", "v0.2.0", head);
    });

    EXPECT_STREQ(error.what(), "git tag failed: exit code 128");
    EXPECT_NE(error.output().find("missing-gpg"), std::string::npos) << error.output();
    EXPECT_GT(std::count(error.output().begin(), error.output().end(), '\n'), 1) << error.output();
    EXPECT_EQ(repository.state(), before);
}

}  // namespace
}  // namespace notch
