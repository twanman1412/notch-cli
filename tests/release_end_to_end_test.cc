// Tests of `notch version --release` as a user runs it: the command line
// through run, real git repositories and real files.

#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "git_test_support.h"
#include "notch/cli.h"
#include "notch/files.h"
#include "notch/version_command.h"
#include "test_support.h"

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

std::string hash7(const std::string &hash) {
    return hash.substr(0, 7);
}

std::string projectFileText(std::string_view version) {
    return "[project]\nname = \"demo\"\nversion = \"" + std::string(version) + "\"\n";
}

bool contains(const std::string &text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

// file's name and content, or that it is missing.
std::string describeFile(const std::filesystem::path &file) {
    if (!std::filesystem::exists(file)) return file.filename().string() + " is missing\n";

    return file.filename().string() + ":\n" + readFile(file);
}

// A repository on branch main, whose top folder is the current folder. It
// holds a Project at Version 0.1.0, committed as "chore: first" and tagged
// v0.1.0, and no Changelog.
class ReleaseEndToEndTest : public testing::Test {
protected:
    ReleaseEndToEndTest()
        : today_(localDate()), current_(root()) {
        track("notch.toml", projectFileText("0.1.0"));
        repository_.commit("chore: first");
        repository_.tag("v0.1.0");
    }

    const std::filesystem::path &root() const { return repository_.dir().path(); }

    std::filesystem::path changelogPath() const { return root() / "CHANGELOG.md"; }

    // Writes content to file, relative to the top folder, and stages it for
    // the next commit.
    void track(const std::string &file, std::string_view content) const {
        repository_.dir().write(file, content);
        repository_.git({"add", "--", file});
    }

    // What git prints for args, without the final newlines.
    std::string gitLine(const std::vector<std::string> &args) const {
        std::string line = repository_.git(args);
        while (line.ends_with('\n')) {
            line.pop_back();
        }

        return line;
    }

    std::string head() const { return gitLine({"rev-parse", "HEAD"}); }

    // The files that HEAD's commit changes, as "<status>\t<path>" lines.
    std::string filesInHead() const {
        return repository_.git({"diff-tree", "--no-commit-id", "--name-status", "--no-renames", "-r", "HEAD"});
    }

    // Everything that a refusal, a dry run or a failed commit must not change:
    // HEAD, the refs, the index, and the Project file and Changelog in folder.
    std::string snapshot(const std::filesystem::path &folder = "") const {
        return repository_.state() + describeFile(root() / folder / "notch.toml") +
               describeFile(root() / folder / "CHANGELOG.md");
    }

    // Checks that a Release of the Project in folder is refused with message,
    // in a real run and in a dry run, and that neither changes anything.
    void expectRefused(const std::string &message, const std::filesystem::path &folder = "") const {
        const std::string file = (root() / folder / "notch.toml").string();
        const std::string before = snapshot(folder);

        for (const std::vector<std::string_view> &args : {
                     std::vector<std::string_view>{"--file", file, "version", "--release"},
                     {"--file", file, "version", "--release", "--dry-run"},
             }) {
            SCOPED_TRACE(args.back());

            const Result result = runNotch(args);

            EXPECT_EQ(result.exit_code, 7);
            EXPECT_EQ(result.out, "");
            EXPECT_EQ(result.err, "notch: " + message + "\n");
            EXPECT_EQ(snapshot(folder), before);
        }
    }

    // Checks that tag is an annotated tag on HEAD's commit whose message is
    // its own name.
    void expectAnnotatedTagOnHead(const std::string &tag) const {
        ASSERT_EQ(gitLine({"tag", "--list", tag}), tag);
        EXPECT_EQ(gitLine({"cat-file", "-t", "refs/tags/" + tag}), "tag");
        EXPECT_EQ(gitLine({"rev-list", "-n", "1", "refs/tags/" + tag}), head());
        EXPECT_EQ(gitLine({"for-each-ref", "--format=%(contents)", "refs/tags/" + tag}), tag);
    }

    // The heading of version's section, dated today. When midnight passed
    // since the test began, text decides which of the two days it is.
    std::string headingIn(const std::string &text, const std::string &version) const {
        const std::string heading = "## " + version + " (" + today_ + ")\n\n";
        if (contains(text, heading)) return heading;

        return "## " + version + " (" + localDate() + ")\n\n";
    }

    TestRepository repository_;

private:
    std::string today_;
    ScopedCurrentPath current_;
};

// Command line

TEST_F(ReleaseEndToEndTest, BothFlagOrdersGiveTheSameOutput) {
    repository_.commit("feat: a");

    const Result release_first = runNotch({"version", "--release", "--dry-run"});
    const Result dry_run_first = runNotch({"version", "--dry-run", "--release"});

    EXPECT_EQ(release_first.exit_code, 0);
    EXPECT_EQ(dry_run_first.exit_code, 0);
    EXPECT_EQ(release_first.out, dry_run_first.out);
    EXPECT_EQ(release_first.err, dry_run_first.err);
}

TEST_F(ReleaseEndToEndTest, WithoutReleaseNothingIsCommittedOrTagged) {
    repository_.commit("feat: a");
    const std::string before = repository_.state();

    const Result result = runNotch({"version"});

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n");
    EXPECT_EQ(result.err, "");
    EXPECT_EQ(repository_.state(), before);
    EXPECT_EQ(readFile(root() / "notch.toml"), projectFileText("0.2.0"));
}

TEST_F(ReleaseEndToEndTest, WithoutReleaseADetachedHeadIsFine) {
    repository_.commit("feat: a");
    repository_.git({"switch", "--quiet", "--detach"});

    const Result result = runNotch({"version"});

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n");
    EXPECT_EQ(result.err, "");
}

TEST_F(ReleaseEndToEndTest, WithoutReleaseUncommittedChangesAreFine) {
    repository_.commit("feat: a");
    track("file.txt", "staged\n");
    repository_.dir().write("file.txt", "unstaged\n");

    const Result result = runNotch({"version"});

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n");
    EXPECT_EQ(result.err, "");
}

// Release

TEST_F(ReleaseEndToEndTest, PrintsTheBumpTheCommitAndTheTag) {
    repository_.commit("feat: a");

    const Result result = runNotch({"version", "--release"});

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\ncommitted " + hash7(head()) + " chore(release): v0.2.0\ntagged v0.2.0\n");
    EXPECT_EQ(result.err, "");
}

TEST_F(ReleaseEndToEndTest, CommitsOnlyTheProjectFileAndTheChangelogOnTheSameBranch) {
    track("CHANGELOG.md", "# Changelog\n");
    const std::string feature = repository_.commit("feat: a");

    const Result result = runNotch({"version", "--release"});

    ASSERT_EQ(result.exit_code, 0) << result.err;
    EXPECT_EQ(gitLine({"symbolic-ref", "HEAD"}), "refs/heads/main");
    EXPECT_EQ(gitLine({"rev-parse", "HEAD^"}), feature);
    EXPECT_EQ(gitLine({"log", "-1", "--format=%B"}), "chore(release): v0.2.0");
    EXPECT_EQ(filesInHead(), "M\tCHANGELOG.md\nM\tnotch.toml\n");
    EXPECT_EQ(repository_.git({"show", "HEAD:notch.toml"}), projectFileText("0.2.0"));
    const std::string changelog = repository_.git({"show", "HEAD:CHANGELOG.md"});
    EXPECT_EQ(changelog, "# Changelog\n\n" + headingIn(changelog, "0.2.0") +
                                 "### Features\n\n- a (" + hash7(feature) + ")\n\n");
}

TEST_F(ReleaseEndToEndTest, PutsAnAnnotatedTagOnTheReleaseCommit) {
    repository_.commit("feat: a");

    const Result result = runNotch({"version", "--release"});

    ASSERT_EQ(result.exit_code, 0) << result.err;
    EXPECT_EQ(gitLine({"log", "-1", "--format=%B"}), "chore(release): v0.2.0");
    expectAnnotatedTagOnHead("v0.2.0");
}

TEST_F(ReleaseEndToEndTest, LeavesNoChangesToTrackedFiles) {
    repository_.commit("feat: a");

    const Result result = runNotch({"version", "--release"});

    ASSERT_EQ(result.exit_code, 0) << result.err;
    EXPECT_EQ(repository_.git({"status", "--porcelain"}), "");
}

TEST_F(ReleaseEndToEndTest, ASecondReleaseRightAwayHasNothingToRelease) {
    repository_.commit("feat: a");
    ASSERT_EQ(runNotch({"version", "--release"}).exit_code, 0);
    const std::string before = snapshot();

    const Result result = runNotch({"version", "--release"});

    EXPECT_EQ(result.exit_code, 4);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "notch: no releasable commits since v0.2.0\n");
    EXPECT_EQ(snapshot(), before);
}

TEST_F(ReleaseEndToEndTest, TheNextReleaseListsOnlyWhatCameAfterTheLastOne) {
    const std::string feature = repository_.commit("feat: a");
    ASSERT_EQ(runNotch({"version", "--release"}).exit_code, 0);
    const std::string fix = repository_.commit("fix: b");

    const Result result = runNotch({"version", "--release"});

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(result.out, "0.2.0 -> 0.2.1\ncommitted " + hash7(head()) + " chore(release): v0.2.1\ntagged v0.2.1\n");
    const std::string changelog = readFile(changelogPath());
    EXPECT_EQ(changelog, "# Changelog\n\n" + headingIn(changelog, "0.2.1") +
                                 "### Bug fixes\n\n- b (" + hash7(fix) + ")\n\n" + headingIn(changelog, "0.2.0") +
                                 "### Features\n\n- a (" + hash7(feature) + ")\n\n");
}

TEST_F(ReleaseEndToEndTest, TheFirstReleaseNeedsNoVersionTagOrChangelog) {
    repository_.git({"tag", "--delete", "v0.1.0"});
    repository_.commit("feat: a");

    const Result result = runNotch({"version", "--release"});

    ASSERT_EQ(result.exit_code, 0) << result.err;
    EXPECT_EQ(filesInHead(), "A\tCHANGELOG.md\nM\tnotch.toml\n");
    expectAnnotatedTagOnHead("v0.2.0");
}

TEST_F(ReleaseEndToEndTest, UntrackedProjectFileAndChangelogBecomeTracked) {
    repository_.git({"rm", "--quiet", "--cached", "notch.toml"});
    repository_.commit("feat: a");
    repository_.dir().write("CHANGELOG.md", "# Changelog\n");

    const Result result = runNotch({"version", "--release"});

    ASSERT_EQ(result.exit_code, 0) << result.err;
    EXPECT_EQ(filesInHead(), "A\tCHANGELOG.md\nA\tnotch.toml\n");
}

TEST_F(ReleaseEndToEndTest, AProjectInASubfolderCommitsItsOwnFiles) {
    track("app/notch.toml", projectFileText("0.1.0"));
    repository_.commit("feat: a", "app/file.txt");
    const std::string file = (root() / "app" / "notch.toml").string();

    const Result result = runNotch({"--file", file, "version", "--release"});

    ASSERT_EQ(result.exit_code, 0) << result.err;
    EXPECT_EQ(filesInHead(), "A\tapp/CHANGELOG.md\nM\tapp/notch.toml\n");
}

TEST_F(ReleaseEndToEndTest, AnotherProjectFileIsCommittedInstead) {
    track("other.toml", projectFileText("0.1.0"));
    repository_.commit("feat: a");

    const Result result = runNotch({"--file", "other.toml", "version", "--release"});

    ASSERT_EQ(result.exit_code, 0) << result.err;
    EXPECT_EQ(filesInHead(), "A\tCHANGELOG.md\nM\tother.toml\n");
    EXPECT_EQ(repository_.git({"show", "HEAD:other.toml"}), projectFileText("0.2.0"));
}

// Release checks

TEST_F(ReleaseEndToEndTest, AShallowCloneIsRefused) {
    repository_.commit("feat: a");
    const TempDir temp;
    const std::filesystem::path clone = temp.path() / "clone";
    repository_.shallowCloneTo(clone);
    const std::string file = (clone / "notch.toml").string();
    const auto clone_snapshot = [&] {
        return repository_.git({"-C", clone.string(), "worktree", "list", "--porcelain"}) +
               repository_.git({"-C", clone.string(), "for-each-ref", "--format=%(refname) %(objectname)"}) +
               repository_.git({"-C", clone.string(), "ls-files", "--stage"}) +
               describeFile(clone / "notch.toml") + describeFile(clone / "CHANGELOG.md");
    };
    const std::string before = clone_snapshot();

    for (const std::vector<std::string_view> &args : {
                 std::vector<std::string_view>{"--file", file, "version", "--release"},
                 {"--file", file, "version", "--release", "--dry-run"},
         }) {
        SCOPED_TRACE(args.back());

        const Result result = runNotch(args);

        EXPECT_EQ(result.exit_code, 7);
        EXPECT_EQ(result.out, "");
        EXPECT_EQ(result.err, "notch: cannot release: this is a shallow clone; fetch the full history and tags first\n");
        EXPECT_EQ(clone_snapshot(), before);
    }
}

TEST_F(ReleaseEndToEndTest, AShallowCloneReleasesOnceItHasTheFullHistoryAndTags) {
    repository_.commit("feat: a");
    const TempDir temp;
    const std::filesystem::path clone = temp.path() / "clone";
    repository_.shallowCloneTo(clone);
    repository_.git({"-C", clone.string(), "fetch", "--quiet", "--unshallow", "--tags"});

    const Result result = runNotch({"--file", (clone / "notch.toml").string(), "version", "--release"});

    EXPECT_EQ(result.exit_code, 0);
    const std::string hash = gitLine({"-C", clone.string(), "rev-parse", "HEAD"});
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\ncommitted " + hash7(hash) + " chore(release): v0.2.0\ntagged v0.2.0\n");
    EXPECT_EQ(result.err, "");
}

TEST_F(ReleaseEndToEndTest, WithoutReleaseAShallowCloneIsFine) {
    repository_.commit("feat: a");
    const TempDir temp;
    const std::filesystem::path clone = temp.path() / "clone";
    repository_.shallowCloneTo(clone);

    const Result result = runNotch({"--file", (clone / "notch.toml").string(), "version"});

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n");
    EXPECT_EQ(result.err, "");
}

TEST_F(ReleaseEndToEndTest, ADetachedHeadIsRefused) {
    repository_.commit("feat: a");
    repository_.git({"switch", "--quiet", "--detach"});

    expectRefused("cannot release: HEAD is not on a branch");
}

TEST_F(ReleaseEndToEndTest, AnUnstagedChangeIsRefused) {
    repository_.commit("feat: a");
    repository_.dir().write("file.txt", "unstaged\n");

    expectRefused("cannot release: tracked files have uncommitted changes");
}

TEST_F(ReleaseEndToEndTest, AStagedChangeIsRefused) {
    repository_.commit("feat: a");
    track("file.txt", "staged\n");

    expectRefused("cannot release: tracked files have uncommitted changes");
}

TEST_F(ReleaseEndToEndTest, ADeletedTrackedFileIsRefused) {
    repository_.commit("feat: a");
    std::filesystem::remove(root() / "file.txt");

    expectRefused("cannot release: tracked files have uncommitted changes");
}

TEST_F(ReleaseEndToEndTest, AChangeOutsideTheProjectRootIsRefused) {
    track("app/notch.toml", projectFileText("0.1.0"));
    repository_.commit("feat: a", "app/file.txt");
    repository_.dir().write("file.txt", "unstaged\n");

    expectRefused("cannot release: tracked files have uncommitted changes", "app");
}

TEST_F(ReleaseEndToEndTest, AnUntrackedFileIsAllowedAndStaysUntracked) {
    repository_.commit("feat: a");
    repository_.dir().write("notes.txt", "mine\n");

    const Result result = runNotch({"version", "--release"});

    ASSERT_EQ(result.exit_code, 0) << result.err;
    EXPECT_EQ(repository_.git({"status", "--porcelain"}), "?? notes.txt\n");
}

TEST_F(ReleaseEndToEndTest, AnExistingTagOnACommitIsRefused) {
    repository_.commit("feat: a");
    repository_.tag("v0.2.0");

    expectRefused("cannot release: tag v0.2.0 already exists");
}

TEST_F(ReleaseEndToEndTest, AnExistingTagOnATreeIsRefused) {
    repository_.commit("feat: a");
    repository_.git({"tag", "--no-sign", "v0.2.0", gitLine({"write-tree"})});

    expectRefused("cannot release: tag v0.2.0 already exists");
}

TEST_F(ReleaseEndToEndTest, ADetachedHeadIsNamedBeforeUncommittedChanges) {
    repository_.commit("feat: a");
    repository_.git({"switch", "--quiet", "--detach"});
    repository_.dir().write("file.txt", "unstaged\n");

    expectRefused("cannot release: HEAD is not on a branch");
}

TEST_F(ReleaseEndToEndTest, UncommittedChangesAreRefusedAlsoWithNothingToRelease) {
    repository_.commit("docs: a");
    repository_.dir().write("file.txt", "unstaged\n");

    expectRefused("cannot release: tracked files have uncommitted changes");
}

TEST_F(ReleaseEndToEndTest, NothingToReleaseExitsWithFourAndChangesNothing) {
    repository_.commit("docs: a");
    const std::string before = snapshot();

    for (const std::vector<std::string_view> &args : {
                 std::vector<std::string_view>{"version", "--release"},
                 {"version", "--release", "--dry-run"},
         }) {
        SCOPED_TRACE(args.back());

        const Result result = runNotch(args);

        EXPECT_EQ(result.exit_code, 4);
        EXPECT_EQ(result.out, "");
        EXPECT_EQ(result.err, "notch: no releasable commits since v0.1.0\n");
        EXPECT_EQ(snapshot(), before);
    }
}

// Dry run

TEST_F(ReleaseEndToEndTest, DryRunPrintsTheSectionThenTheCommitAndTagAndChangesNothing) {
    track("CHANGELOG.md", "# Changelog\r\n");
    const std::string feature = repository_.commit("feat: a");
    const std::string before = snapshot();

    const Result plain = runNotch({"version", "--dry-run"});
    const Result result = runNotch({"version", "--release", "--dry-run"});

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n\n" + headingIn(result.out, "0.2.0") +
                                  "### Features\n\n- a (" + hash7(feature) +
                                  ")\n\nwould commit chore(release): v0.2.0\nwould tag v0.2.0\n");
    EXPECT_TRUE(result.out.starts_with(plain.out)) << result.out;
    EXPECT_EQ(result.err, "");
    EXPECT_EQ(snapshot(), before);
}

// Failures

TEST_F(ReleaseEndToEndTest, AFailingHookIsShownAndEverythingIsRestored) {
    track("CHANGELOG.md", "# Changelog\r\n\r\nno final newline");
    repository_.commit("feat: a");
    repository_.addHook("pre-commit", "echo one >&2\necho two >&2\nexit 1\n");
    const std::string before = snapshot();

    const Result result = runNotch({"version", "--release"});

    EXPECT_EQ(result.exit_code, 5);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n");
    EXPECT_EQ(result.err, "one\ntwo\nnotch: git commit failed: exit code 1\n");
    EXPECT_EQ(snapshot(), before);
}

TEST_F(ReleaseEndToEndTest, AFailingHookLeavesNoNewChangelogBehind) {
    repository_.commit("feat: a");
    repository_.addHook("pre-commit", "exit 1\n");
    const std::string before = snapshot();

    const Result result = runNotch({"version", "--release"});

    EXPECT_EQ(result.exit_code, 5);
    EXPECT_EQ(result.err, "notch: git commit failed: exit code 1\n");
    EXPECT_FALSE(std::filesystem::exists(changelogPath()));
    EXPECT_EQ(repository_.git({"ls-files", "--", "CHANGELOG.md"}), "");
    EXPECT_EQ(snapshot(), before);
}

TEST_F(ReleaseEndToEndTest, TheSameCommandReleasesOnceTheHookIsGone) {
    repository_.commit("feat: a");
    repository_.addHook("pre-commit", "exit 1\n");
    ASSERT_EQ(runNotch({"version", "--release"}).exit_code, 5);
    std::filesystem::remove(root() / ".git" / "hooks" / "pre-commit");

    const Result result = runNotch({"version", "--release"});

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\ncommitted " + hash7(head()) + " chore(release): v0.2.0\ntagged v0.2.0\n");
    EXPECT_EQ(result.err, "");
}

TEST_F(ReleaseEndToEndTest, AFailingTagKeepsTheCommitAndPrintsTheCommandThatFinishes) {
    const std::string feature = repository_.commit("feat: a");
    const TempDir empty;
    repository_.git({"config", "tag.gpgSign", "true"});
    repository_.git({"config", "gpg.program", (empty.path() / "missing-gpg").generic_string()});

    const Result result = runNotch({"version", "--release"});

    ASSERT_EQ(result.exit_code, 5) << result.err;
    EXPECT_EQ(gitLine({"rev-parse", "HEAD^"}), feature);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\ncommitted " + hash7(head()) + " chore(release): v0.2.0\n");
    EXPECT_EQ(gitLine({"tag", "--list", "v0.2.0"}), "");
    EXPECT_EQ(readFile(root() / "notch.toml"), projectFileText("0.2.0"));
    const std::string changelog = readFile(changelogPath());
    EXPECT_TRUE(contains(changelog, headingIn(changelog, "0.2.0"))) << changelog;
    EXPECT_EQ(repository_.git({"status", "--porcelain"}), "");

    // git's own words come first, then notch's two lines.
    const std::string failed = "\nnotch: git tag failed: exit code ";
    const std::string finish = "\nnotch: v0.2.0 is committed but not tagged; finish with: ";
    const std::string command = "git tag -a v0.2.0 -m v0.2.0 " + head();
    EXPECT_FALSE(result.err.starts_with("notch: ")) << result.err;
    EXPECT_TRUE(contains(result.err, failed)) << result.err;
    ASSERT_TRUE(result.err.ends_with(finish + command + "\n")) << result.err;
    EXPECT_LT(result.err.find(failed), result.err.find(finish));

    // Once signing works, or is off, the printed command finishes the Release.
    repository_.git({"config", "tag.gpgSign", "false"});
    std::istringstream words(result.err.substr(result.err.find(finish) + finish.size()));
    std::string word;
    words >> word;
    ASSERT_EQ(word, "git");
    std::vector<std::string> args;
    while (words >> word) {
        args.push_back(word);
    }
    repository_.git(args);

    expectAnnotatedTagOnHead("v0.2.0");
}

TEST_F(ReleaseEndToEndTest, AnIgnoredChangelogFailsTheCommitAndIsRestored) {
    track(".gitignore", "CHANGELOG.md\n");
    repository_.commit("feat: a");
    repository_.dir().write("CHANGELOG.md", "# Mine\n");
    const std::string before = snapshot();

    const Result result = runNotch({"version", "--release"});

    EXPECT_EQ(result.exit_code, 5);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n");
    EXPECT_TRUE(contains(result.err, "\nnotch: git add failed: exit code ")) << result.err;
    EXPECT_FALSE(contains(result.err, "cannot restore")) << result.err;
    EXPECT_EQ(snapshot(), before);
}

TEST_F(ReleaseEndToEndTest, AnUnfinishedMergeFailsTheCommitAndStaysUnfinished) {
    repository_.git({"switch", "--quiet", "-c", "side"});
    const std::string side = repository_.commit("fix: b", "side.txt");
    repository_.git({"switch", "--quiet", "main"});
    repository_.commit("feat: a");
    // "ours" keeps the tree as it is, so there are no uncommitted changes to refuse.
    repository_.git({"merge", "--quiet", "--no-commit", "--no-ff", "-s", "ours", "side"});
    ASSERT_EQ(gitLine({"rev-parse", "MERGE_HEAD"}), side);
    const std::string before = snapshot();

    const Result result = runNotch({"version", "--release"});

    EXPECT_EQ(result.exit_code, 5);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n");
    // git's own words, which differ by version, come first.
    EXPECT_TRUE(contains(result.err, "\nnotch: git commit failed: exit code ")) << result.err;
    EXPECT_FALSE(contains(result.err, "cannot restore")) << result.err;
    EXPECT_EQ(snapshot(), before);
    EXPECT_EQ(gitLine({"rev-parse", "MERGE_HEAD"}), side);
}

#ifndef _WIN32

// Creating a symlink on Windows needs a privilege that tests may lack.

TEST_F(ReleaseEndToEndTest, ALinkedChangelogCommitsTheFileItLeadsToAndStaysALink) {
    track("docs/log.md", "# Changelog\n");
    std::filesystem::create_symlink("docs/log.md", changelogPath());
    repository_.git({"add", "--", "CHANGELOG.md"});
    repository_.commit("feat: a");

    const Result result = runNotch({"version", "--release"});

    ASSERT_EQ(result.exit_code, 0) << result.err;
    EXPECT_EQ(filesInHead(), "M\tdocs/log.md\nM\tnotch.toml\n");
    ASSERT_TRUE(std::filesystem::is_symlink(changelogPath()));
    EXPECT_EQ(std::filesystem::read_symlink(changelogPath()), "docs/log.md");
    EXPECT_EQ(repository_.git({"status", "--porcelain"}), "");
}

TEST_F(ReleaseEndToEndTest, ALinkedProjectFileCommitsTheFileItLeadsToAndStaysALink) {
    const std::filesystem::path link = root() / "notch.toml";
    track("config/demo.toml", projectFileText("0.1.0"));
    std::filesystem::remove(link);
    std::filesystem::create_symlink("config/demo.toml", link);
    repository_.git({"add", "--", "notch.toml"});
    repository_.commit("feat: a");

    const Result result = runNotch({"version", "--release"});

    ASSERT_EQ(result.exit_code, 0) << result.err;
    EXPECT_EQ(filesInHead(), "A\tCHANGELOG.md\nM\tconfig/demo.toml\n");
    EXPECT_EQ(repository_.git({"show", "HEAD:config/demo.toml"}), projectFileText("0.2.0"));
    ASSERT_TRUE(std::filesystem::is_symlink(link));
    EXPECT_EQ(std::filesystem::read_symlink(link), "config/demo.toml");
    EXPECT_EQ(repository_.git({"status", "--porcelain"}), "");
}

TEST_F(ReleaseEndToEndTest, AChangelogLinkedToOutsideTheRepositoryFailsTheCommitAndIsRestored) {
    const TempDir outside;
    const std::filesystem::path log = outside.write("log.md", "# Mine\n");
    std::filesystem::create_symlink(log, changelogPath());
    repository_.git({"add", "--", "CHANGELOG.md"});
    repository_.commit("feat: a");
    const std::string before = snapshot();

    const Result result = runNotch({"version", "--release"});

    EXPECT_EQ(result.exit_code, 5);
    EXPECT_EQ(result.out, "0.1.0 -> 0.2.0\n");
    EXPECT_TRUE(contains(result.err, "\nnotch: git add failed: exit code ")) << result.err;
    EXPECT_FALSE(contains(result.err, "cannot restore")) << result.err;
    EXPECT_EQ(snapshot(), before);
    ASSERT_TRUE(std::filesystem::is_symlink(changelogPath()));
    EXPECT_EQ(std::filesystem::read_symlink(changelogPath()), log);
    EXPECT_EQ(readFile(log), "# Mine\n");
}

#endif  // _WIN32

}  // namespace
}  // namespace notch
