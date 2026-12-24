#ifndef NOTCH_TESTS_GIT_TEST_SUPPORT_H_
#define NOTCH_TESTS_GIT_TEST_SUPPORT_H_

// A header-only helper for tests that need a real git repository.

#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "notch/process.h"
#include "test_support.h"

namespace notch {

// A throwaway git repository, removed on destruction.
//
// While it lives, git ignores the machine's and the user's configuration, for
// this class and for the code under test alike: GIT_CONFIG_GLOBAL is an empty
// file, GIT_CONFIG_NOSYSTEM is 1, and GIT_DIR, GIT_WORK_TREE and
// GIT_INDEX_FILE are unset. The old values come back on destruction. git is
// looked up once, on construction, so a test may change PATH afterwards.
class TestRepository {
public:
    // Creates the repository in a new folder, on branch main, with a user name
    // and email and no commits. Throws std::runtime_error when git is not on
    // the PATH or fails.
    TestRepository()
        : git_config_global_("GIT_CONFIG_GLOBAL", outside_.write("gitconfig", "").string()),
          git_config_nosystem_("GIT_CONFIG_NOSYSTEM", "1"),
          git_dir_("GIT_DIR", std::nullopt),
          git_work_tree_("GIT_WORK_TREE", std::nullopt),
          git_index_file_("GIT_INDEX_FILE", std::nullopt),
          program_(gitProgram()) {
        git({"init", "--quiet", "-b", "main"});
        git({"config", "user.name", "Test"});
        git({"config", "user.email", "test@example.com"});
    }

    TestRepository(const TestRepository &) = delete;
    TestRepository &operator=(const TestRepository &) = delete;

    // The work tree's top folder.
    const TempDir &dir() const { return dir_; }

    // Runs git with args in the top folder and returns its stdout unchanged,
    // final newline included. Throws std::runtime_error with git's stderr when
    // it exits non-zero, and StepStartError, which is one too, when it can't be
    // started.
    std::string git(const std::vector<std::string> &args) const {
        const CapturedResult result = runCaptured(program_, args, dir_.path());
        if (result.exit_code != 0) {
            std::string command = "git";
            for (const std::string &arg : args) {
                command += " " + arg;
            }
            throw std::runtime_error(command + " exited with " + std::to_string(result.exit_code) + ": " + result.err);
        }

        return result.out;
    }

    // Appends the line "change" to file, relative to the top folder, creating
    // it and its parent folders when missing. Commits that and anything already
    // staged with exactly message, byte for byte (no newline is added), and
    // returns the full hash. message may be empty. Throws std::runtime_error
    // when it fails.
    std::string commit(const std::string &message, const std::filesystem::path &file = "file.txt") const {
        const std::filesystem::path changed = dir_.path() / file;
        std::filesystem::create_directories(changed.parent_path());

        std::ofstream stream(changed, std::ios::binary | std::ios::app);
        stream << "change\n";
        stream.close();
        if (!stream) throw std::runtime_error("cannot write " + changed.string());

        // -m would add a final newline, so the message goes through a file.
        const std::filesystem::path message_file = outside_.write("message", message);

        git({"add", "--", file.generic_string()});
        git({"commit", "--quiet", "--cleanup=verbatim", "--allow-empty-message", "-F", message_file.string()});

        std::string hash = git({"rev-parse", "HEAD"});
        while (!hash.empty() && (hash.back() == '\n' || hash.back() == '\r')) {
            hash.pop_back();
        }

        return hash;
    }

    // Installs an executable hook, such as "pre-commit", replacing any earlier
    // one. script is what follows "#!/bin/sh\n". The hook is the file
    // .git/hooks/<name>; remove that to uninstall it. Throws
    // std::runtime_error when it can't be written.
    void addHook(const std::string &name, std::string_view script) const {
        const std::filesystem::path hook = dir_.write(std::filesystem::path(".git/hooks") / name, "#!/bin/sh\n" + std::string(script));
        std::filesystem::permissions(hook, std::filesystem::perms::owner_exec, std::filesystem::perm_options::add);
    }

    // Clones HEAD's branch with --depth 1 through a file:// URL into folder,
    // an absolute path that must be empty or missing, and sets the same user
    // name and email there. The clone's remote is this repository, so
    // "git fetch --unshallow --tags" works in it. Tags on commits other than
    // HEAD are left out. Throws std::runtime_error when it fails.
    void shallowCloneTo(const std::filesystem::path &folder) const {
        // An absolute path starts with "/" on Unix, but with a drive on Windows.
        std::string path = dir_.path().generic_string();
        if (!path.starts_with('/')) {
            path.insert(0, "/");
        }

        git({"clone", "--quiet", "--depth", "1", "file://" + path, folder.string()});
        git({"-C", folder.string(), "config", "user.name", "Test"});
        git({"-C", folder.string(), "config", "user.email", "test@example.com"});
    }

    // What HEAD is on, its commit, every ref with its object, and the index
    // entries, as text. Equal before and after means that none of them
    // changed. Works on a detached HEAD and without commits too. Only reads
    // the repository. Throws std::runtime_error when git fails.
    std::string state() const {
        // The first command names HEAD's branch, or says that it is detached.
        return git({"worktree", "list", "--porcelain"}) +
               git({"for-each-ref", "--format=%(refname) %(objectname)"}) +
               git({"ls-files", "--stage"});
    }

    // Puts the lightweight tag name on HEAD. Throws std::runtime_error when it
    // fails, also when the tag exists. For an annotated tag, use git().
    void tag(const std::string &name) const { git({"tag", "--no-sign", name}); }

private:
    static std::filesystem::path gitProgram() {
        const std::optional<std::filesystem::path> program = findOnPath("git");
        if (!program) throw std::runtime_error("the tests need git on the PATH");

        return *program;
    }

    // Files git needs that must not show up in the work tree. Declared first:
    // the constructor writes the empty configuration into it.
    TempDir outside_;
    TempDir dir_;
    ScopedEnvironmentVariable git_config_global_;
    ScopedEnvironmentVariable git_config_nosystem_;
    ScopedEnvironmentVariable git_dir_;
    ScopedEnvironmentVariable git_work_tree_;
    ScopedEnvironmentVariable git_index_file_;
    std::filesystem::path program_;
};

}  // namespace notch

#endif  // NOTCH_TESTS_GIT_TEST_SUPPORT_H_
