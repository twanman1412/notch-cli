#include "notch/files.h"

#ifndef _WIN32
#include <sys/resource.h>

#include <csignal>
#endif

#include <cstddef>
#include <filesystem>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>

#include <gtest/gtest.h>

#include "test_support.h"

namespace notch {
namespace {

// The code of the std::system_error that action throws, or an empty code
// when it throws nothing.
template <typename Action>
std::error_code errorOf(Action action) {
    try {
        action();
    } catch (const std::system_error &error) {
        return error.code();
    }

    return {};
}

// How many entries folder holds, hidden ones included.
std::ptrdiff_t entryCount(const std::filesystem::path &folder) {
    return std::distance(std::filesystem::directory_iterator(folder), std::filesystem::directory_iterator());
}

// Every kind of byte that a text mode stream would change or stop at.
constexpr std::string_view kRawBytes("a\r\nb\nc\r\0\x1a\xff\n", 11);

TEST(FilesTest, readFileReturnsTheExactBytes) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("file.txt", kRawBytes);

    EXPECT_EQ(readFile(file), kRawBytes);
}

TEST(FilesTest, readFileReturnsNothingForAnEmptyFile) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("file.txt", "");

    EXPECT_EQ(readFile(file), "");
}

TEST(FilesTest, readFileReportsAMissingFile) {
    const TempDir temp;

    const std::error_code error = errorOf([&] { readFile(temp.path() / "missing.txt"); });

    EXPECT_EQ(error, std::errc::no_such_file_or_directory);
}

TEST(FilesTest, readFileReportsAFolder) {
    const TempDir temp;

    const std::error_code error = errorOf([&] { readFile(temp.path()); });

    EXPECT_EQ(error, std::errc::is_a_directory);
}

TEST(FilesTest, writeCreatesAMissingFileAndNothingElse) {
    const TempDir temp;
    const std::filesystem::path file = temp.path() / "file.txt";

    writeFileAtomically(file, "new");

    EXPECT_EQ(readFile(file), "new");
    EXPECT_EQ(entryCount(temp.path()), 1);
}

TEST(FilesTest, writeReplacesTheWholeFileAndLeavesNothingElse) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("file.txt", "a longer old content");

    writeFileAtomically(file, "new");

    EXPECT_EQ(readFile(file), "new");
    EXPECT_EQ(entryCount(temp.path()), 1);
}

TEST(FilesTest, writeKeepsTheExactBytes) {
    const TempDir temp;
    const std::filesystem::path file = temp.path() / "file.txt";

    writeFileAtomically(file, kRawBytes);

    EXPECT_EQ(readFile(file), kRawBytes);
    EXPECT_EQ(std::filesystem::file_size(file), kRawBytes.size());
}

TEST(FilesTest, writeAcceptsEmptyContent) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("file.txt", "old");

    writeFileAtomically(file, "");

    EXPECT_EQ(readFile(file), "");
}

TEST(FilesTest, writeAcceptsAPathRelativeToTheCurrentFolder) {
    const TempDir temp;
    const ScopedCurrentPath current(temp.path());

    writeFileAtomically("file.txt", "new");

    EXPECT_EQ(readFile(temp.path() / "file.txt"), "new");
}

TEST(FilesTest, writeReportsAFolderAndLeavesItAsItWas) {
    const TempDir temp;
    const std::filesystem::path folder = temp.mkdir("folder");

    const std::error_code error = errorOf([&] { writeFileAtomically(folder, "new"); });

    EXPECT_EQ(error, std::errc::is_a_directory);
    EXPECT_TRUE(std::filesystem::is_directory(folder));
    EXPECT_EQ(entryCount(folder), 0);
    EXPECT_EQ(entryCount(temp.path()), 1);
}

TEST(FilesTest, writeReportsAMissingFolderAndDoesNotCreateIt) {
    const TempDir temp;

    const std::error_code error = errorOf([&] { writeFileAtomically(temp.path() / "missing" / "file.txt", "new"); });

    EXPECT_EQ(error, std::errc::no_such_file_or_directory);
    EXPECT_EQ(entryCount(temp.path()), 0);
}

TEST(FilesTest, writeReplacesAReadOnlyFileAndKeepsItReadOnly) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("file.txt", "old");
    constexpr std::filesystem::perms kWrite = std::filesystem::perms::owner_write | std::filesystem::perms::group_write | std::filesystem::perms::others_write;
    std::filesystem::permissions(file, kWrite, std::filesystem::perm_options::remove);

    writeFileAtomically(file, "new");

    EXPECT_EQ(readFile(file), "new");
    EXPECT_EQ(std::filesystem::status(file).permissions() & kWrite, std::filesystem::perms::none);
    EXPECT_EQ(entryCount(temp.path()), 1);
}

#ifndef _WIN32

// Makes every write past size bytes of a file fail with EFBIG, for as long
// as it lives.
class ScopedFileSizeLimit {
public:
    explicit ScopedFileSizeLimit(rlim_t size)
        : previous_handler_(std::signal(SIGXFSZ, SIG_IGN)) {
        getrlimit(RLIMIT_FSIZE, &previous_);
        rlimit limit = previous_;
        limit.rlim_cur = size;
        setrlimit(RLIMIT_FSIZE, &limit);
    }

    ScopedFileSizeLimit(const ScopedFileSizeLimit &) = delete;
    ScopedFileSizeLimit &operator=(const ScopedFileSizeLimit &) = delete;

    ~ScopedFileSizeLimit() {
        setrlimit(RLIMIT_FSIZE, &previous_);
        std::signal(SIGXFSZ, previous_handler_);
    }

private:
    void (*previous_handler_)(int);
    rlimit previous_{};
};

TEST(FilesTest, writeThatFailsHalfwayKeepsTheOriginalAndLeavesNothingElse) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("file.txt", "old");
    const std::string content(100'000, 'x');

    std::error_code error;
    {
        const ScopedFileSizeLimit limit(10);
        error = errorOf([&] { writeFileAtomically(file, content); });
    }

    EXPECT_EQ(error, std::errc::file_too_large);
    EXPECT_EQ(readFile(file), "old");
    EXPECT_EQ(entryCount(temp.path()), 1);
}

TEST(FilesTest, writeThatFailsOnlyWhenClosingIsReported) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("file.txt", "old");

    // Small enough to stay in the stream's buffer until it is closed.
    std::error_code error;
    {
        const ScopedFileSizeLimit limit(10);
        error = errorOf([&] { writeFileAtomically(file, "more than ten bytes"); });
    }

    EXPECT_EQ(error, std::errc::file_too_large);
    EXPECT_EQ(readFile(file), "old");
    EXPECT_EQ(entryCount(temp.path()), 1);
}

TEST(FilesTest, writeKeepsThePermissionsOfAnExistingFile) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("file.txt", "old");
    const auto permissions = static_cast<std::filesystem::perms>(0751);
    std::filesystem::permissions(file, permissions);

    writeFileAtomically(file, "new");

    EXPECT_EQ(std::filesystem::status(file).permissions(), permissions);
}

TEST(FilesTest, writeFollowsAChainOfRelativeSymlinksAndKeepsThem) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("real/file.txt", "old");
    std::filesystem::create_symlink("file.txt", temp.path() / "real" / "inner.txt");
    const std::filesystem::path link = temp.path() / "link.txt";
    std::filesystem::create_symlink("real/inner.txt", link);

    writeFileAtomically(link, "new");

    EXPECT_EQ(readFile(file), "new");
    EXPECT_FALSE(std::filesystem::is_symlink(file));
    EXPECT_EQ(std::filesystem::read_symlink(link), "real/inner.txt");
    EXPECT_EQ(std::filesystem::read_symlink(temp.path() / "real" / "inner.txt"), "file.txt");
    EXPECT_EQ(entryCount(temp.path()), 2);
    EXPECT_EQ(entryCount(temp.path() / "real"), 2);
}

TEST(FilesTest, writeCreatesTheMissingFileASymlinkLeadsTo) {
    const TempDir temp;
    const std::filesystem::path file = temp.path() / "file.txt";
    const std::filesystem::path link = temp.path() / "link.txt";
    std::filesystem::create_symlink(file, link);

    writeFileAtomically(link, "new");

    EXPECT_TRUE(std::filesystem::is_symlink(link));
    EXPECT_FALSE(std::filesystem::is_symlink(file));
    EXPECT_EQ(readFile(file), "new");
}

TEST(FilesTest, writeReportsASymlinkLoop) {
    const TempDir temp;
    const std::filesystem::path link = temp.path() / "link.txt";
    std::filesystem::create_symlink("link.txt", link);

    const std::error_code error = errorOf([&] { writeFileAtomically(link, "new"); });

    EXPECT_EQ(error, std::errc::too_many_symbolic_link_levels);
    EXPECT_TRUE(std::filesystem::is_symlink(link));
    EXPECT_EQ(entryCount(temp.path()), 1);
}

#endif

}  // namespace
}  // namespace notch
