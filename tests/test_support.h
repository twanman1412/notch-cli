#ifndef NOTCH_TESTS_TEST_SUPPORT_H_
#define NOTCH_TESTS_TEST_SUPPORT_H_

// Header-only helpers shared by the tests.

#include <stdlib.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace notch {

// A unique, empty folder under the system's temporary folder, removed with
// everything in it on destruction.
class TempDir {
public:
    // Creates the folder. Throws std::runtime_error when it cannot.
    TempDir() {
        static std::atomic<unsigned> counter{0};
        const std::filesystem::path base = std::filesystem::temp_directory_path();
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();

        for (int attempt = 0; attempt < 100; ++attempt) {
            const std::string name = "notch-test-" + std::to_string(stamp) + "-" + std::to_string(counter++);
            std::error_code error;
            if (std::filesystem::create_directory(base / name, error)) {
                path_ = std::filesystem::canonical(base / name);
                return;
            }
        }

        throw std::runtime_error("cannot create a temporary folder in " + base.string());
    }

    TempDir(const TempDir &) = delete;
    TempDir &operator=(const TempDir &) = delete;

    ~TempDir() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    // The folder's absolute path, with symlinks resolved.
    const std::filesystem::path &path() const { return path_; }

    // Writes content to relative (inside this folder), creating its parent
    // folders. Returns the file's absolute path, with native separators.
    // Throws std::runtime_error when the file cannot be written.
    std::filesystem::path write(const std::filesystem::path &relative, std::string_view content) const {
        const std::filesystem::path file = nativePath(relative);
        std::filesystem::create_directories(file.parent_path());

        std::ofstream stream(file, std::ios::binary);
        stream << content;
        if (!stream) throw std::runtime_error("cannot write " + file.string());

        return file;
    }

    // Creates the folder relative (inside this folder) and its parents.
    // Returns its absolute path, with native separators.
    std::filesystem::path mkdir(const std::filesystem::path &relative) const {
        const std::filesystem::path folder = nativePath(relative);
        std::filesystem::create_directories(folder);

        return folder;
    }

private:
    // relative inside this folder, with native separators, so "a/b" compares
    // equal to the paths notch prints on Windows.
    std::filesystem::path nativePath(const std::filesystem::path &relative) const {
        std::filesystem::path path = path_ / relative;
        return path.make_preferred();
    }

    std::filesystem::path path_;
};

// Sets the current folder for as long as it lives, then restores the old one.
class ScopedCurrentPath {
public:
    // Changes the current folder to folder. Throws std::filesystem::filesystem_error
    // when it cannot.
    explicit ScopedCurrentPath(const std::filesystem::path &folder)
        : previous_(std::filesystem::current_path()) {
        std::filesystem::current_path(folder);
    }

    ScopedCurrentPath(const ScopedCurrentPath &) = delete;
    ScopedCurrentPath &operator=(const ScopedCurrentPath &) = delete;

    ~ScopedCurrentPath() {
        std::error_code error;
        std::filesystem::current_path(previous_, error);
    }

private:
    std::filesystem::path previous_;
};

// Sets a variable in the test process's environment, or unsets it, for as
// long as it lives, then restores its old value, or unsets it when it had
// none. Programs started meanwhile see the change. Not for use while another
// thread reads or changes the environment. Several for the same name must be
// destroyed in reverse order, as local variables and members are.
class ScopedEnvironmentVariable {
public:
    // Sets name to value, or unsets it when value is std::nullopt. On Windows
    // an empty value unsets it too, since a variable can't be empty there.
    // Throws std::runtime_error when the environment can't be read or changed.
    ScopedEnvironmentVariable(std::string name, const std::optional<std::string> &value)
        : name_(std::move(name)), previous_(read(name_)) {
        if (!assign(name_, value)) throw std::runtime_error("cannot change the environment variable " + name_);
    }

    ScopedEnvironmentVariable(const ScopedEnvironmentVariable &) = delete;
    ScopedEnvironmentVariable &operator=(const ScopedEnvironmentVariable &) = delete;

    ~ScopedEnvironmentVariable() { assign(name_, previous_); }

private:
#ifdef _WIN32
    // Frees what _dupenv_s allocates.
    struct FreeDeleter {
        void operator()(char *memory) const { free(memory); }
    };
#endif

    // The value of name, or std::nullopt when it is not set.
    static std::optional<std::string> read(const std::string &name) {
#ifdef _WIN32
        char *buffer = nullptr;
        std::size_t size = 0;
        const bool failed = _dupenv_s(&buffer, &size, name.c_str()) != 0;
        const std::unique_ptr<char, FreeDeleter> value(buffer);
        if (failed) throw std::runtime_error("cannot read the environment variable " + name);
        if (value == nullptr) return std::nullopt;

        return std::string(value.get());
#else
        const char *value = getenv(name.c_str());
        if (value == nullptr) return std::nullopt;

        return std::string(value);
#endif
    }

    // Sets or unsets name. Returns whether it worked.
    static bool assign(const std::string &name, const std::optional<std::string> &value) {
#ifdef _WIN32
        // An empty value removes the variable.
        return _putenv_s(name.c_str(), value ? value->c_str() : "") == 0;
#else
        if (!value) return unsetenv(name.c_str()) == 0;

        return setenv(name.c_str(), value->c_str(), 1) == 0;
#endif
    }

    std::string name_;
    std::optional<std::string> previous_;
};

}  // namespace notch

#endif  // NOTCH_TESTS_TEST_SUPPORT_H_
