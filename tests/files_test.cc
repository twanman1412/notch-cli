#include "notch/files.h"

#ifndef _WIN32
#include <sys/resource.h>
#endif

#include <csignal>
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

TEST(FilesTest, ReadFileReturnsTheExactBytes) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("file.txt", kRawBytes);

    EXPECT_EQ(readFile(file), kRawBytes);
}

TEST(FilesTest, ReadFileReturnsNothingForAnEmptyFile) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("file.txt", "");

    EXPECT_EQ(readFile(file), "");
}

TEST(FilesTest, ReadFileReportsAMissingFile) {
    const TempDir temp;

    const std::error_code error = errorOf([&] { readFile(temp.path() / "missing.txt"); });

    EXPECT_EQ(error, std::errc::no_such_file_or_directory);
}

TEST(FilesTest, ReadFileReportsAFolder) {
    const TempDir temp;

    const std::error_code error = errorOf([&] { readFile(temp.path()); });

    EXPECT_EQ(error, std::errc::is_a_directory);
}

TEST(FilesTest, WriteCreatesAMissingFileAndNothingElse) {
    const TempDir temp;
    const std::filesystem::path file = temp.path() / "file.txt";

    writeFileAtomically(file, "new");

    EXPECT_EQ(readFile(file), "new");
    EXPECT_EQ(entryCount(temp.path()), 1);
}

TEST(FilesTest, WriteReplacesTheWholeFileAndLeavesNothingElse) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("file.txt", "a longer old content");

    writeFileAtomically(file, "new");

    EXPECT_EQ(readFile(file), "new");
    EXPECT_EQ(entryCount(temp.path()), 1);
}

TEST(FilesTest, WriteKeepsTheExactBytes) {
    const TempDir temp;
    const std::filesystem::path file = temp.path() / "file.txt";

    writeFileAtomically(file, kRawBytes);

    EXPECT_EQ(readFile(file), kRawBytes);
    EXPECT_EQ(std::filesystem::file_size(file), kRawBytes.size());
}

TEST(FilesTest, WriteAcceptsEmptyContent) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("file.txt", "old");

    writeFileAtomically(file, "");

    EXPECT_EQ(readFile(file), "");
}

TEST(FilesTest, WriteAcceptsAPathRelativeToTheCurrentFolder) {
    const TempDir temp;
    const ScopedCurrentPath current(temp.path());

    writeFileAtomically("file.txt", "new");

    EXPECT_EQ(readFile(temp.path() / "file.txt"), "new");
}

TEST(FilesTest, WriteReportsAFolderAndLeavesItAsItWas) {
    const TempDir temp;
    const std::filesystem::path folder = temp.mkdir("folder");

    const std::error_code error = errorOf([&] { writeFileAtomically(folder, "new"); });

    EXPECT_EQ(error, std::errc::is_a_directory);
    EXPECT_TRUE(std::filesystem::is_directory(folder));
    EXPECT_EQ(entryCount(folder), 0);
    EXPECT_EQ(entryCount(temp.path()), 1);
}

TEST(FilesTest, WriteReportsAMissingFolderAndDoesNotCreateIt) {
    const TempDir temp;

    const std::error_code error = errorOf([&] { writeFileAtomically(temp.path() / "missing" / "file.txt", "new"); });

    EXPECT_EQ(error, std::errc::no_such_file_or_directory);
    EXPECT_EQ(entryCount(temp.path()), 0);
}

TEST(FilesTest, WriteReplacesAReadOnlyFileAndKeepsItReadOnly) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("file.txt", "old");
    constexpr std::filesystem::perms kWrite = std::filesystem::perms::owner_write | std::filesystem::perms::group_write | std::filesystem::perms::others_write;
    std::filesystem::permissions(file, kWrite, std::filesystem::perm_options::remove);

    writeFileAtomically(file, "new");

    EXPECT_EQ(readFile(file), "new");
    EXPECT_EQ(std::filesystem::status(file).permissions() & kWrite, std::filesystem::perms::none);
    EXPECT_EQ(entryCount(temp.path()), 1);
}

TEST(FilesTest, WriteTargetOfAPlainFileIsTheFileItself) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("folder/file.txt", "old");

    EXPECT_EQ(writeTarget(file), file);
    EXPECT_EQ(readFile(file), "old");
}

TEST(FilesTest, WriteTargetOfAMissingFileIsThatFileAndCreatesNothing) {
    const TempDir temp;
    const std::filesystem::path file = temp.path() / "file.txt";

    EXPECT_EQ(writeTarget(file), file);
    EXPECT_EQ(entryCount(temp.path()), 0);
}

TEST(FilesTest, WriteTargetInAMissingFolderKeepsThePathAndCreatesNothing) {
    const TempDir temp;
    const std::filesystem::path file = temp.path() / "missing" / "file.txt";

    EXPECT_EQ(writeTarget(file), file);
    EXPECT_EQ(entryCount(temp.path()), 0);
}

TEST(FilesTest, WriteTargetMakesARelativePathAbsolute) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("file.txt", "old");
    const std::filesystem::path folder = temp.mkdir("folder");
    const ScopedCurrentPath current(folder);

    EXPECT_EQ(writeTarget("../file.txt"), file);
    EXPECT_EQ(writeTarget("new.txt"), folder / "new.txt");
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

TEST(FilesTest, WriteThatFailsHalfwayKeepsTheOriginalAndLeavesNothingElse) {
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

TEST(FilesTest, WriteThatFailsOnlyWhenClosingIsReported) {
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

TEST(FilesTest, WriteKeepsThePermissionsOfAnExistingFile) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("file.txt", "old");
    const auto permissions = static_cast<std::filesystem::perms>(0751);
    std::filesystem::permissions(file, permissions);

    writeFileAtomically(file, "new");

    EXPECT_EQ(std::filesystem::status(file).permissions(), permissions);
}

TEST(FilesTest, WriteFollowsAChainOfRelativeSymlinksAndKeepsThem) {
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

TEST(FilesTest, WriteCreatesTheMissingFileASymlinkLeadsTo) {
    const TempDir temp;
    const std::filesystem::path file = temp.path() / "file.txt";
    const std::filesystem::path link = temp.path() / "link.txt";
    std::filesystem::create_symlink(file, link);

    writeFileAtomically(link, "new");

    EXPECT_TRUE(std::filesystem::is_symlink(link));
    EXPECT_FALSE(std::filesystem::is_symlink(file));
    EXPECT_EQ(readFile(file), "new");
}

TEST(FilesTest, WriteReportsASymlinkLoop) {
    const TempDir temp;
    const std::filesystem::path link = temp.path() / "link.txt";
    std::filesystem::create_symlink("link.txt", link);

    const std::error_code error = errorOf([&] { writeFileAtomically(link, "new"); });

    EXPECT_EQ(error, std::errc::too_many_symbolic_link_levels);
    EXPECT_TRUE(std::filesystem::is_symlink(link));
    EXPECT_EQ(entryCount(temp.path()), 1);
}

TEST(FilesTest, WriteTargetFollowsAChainOfRelativeSymlinks) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("real/file.txt", "old");
    std::filesystem::create_symlink("file.txt", temp.path() / "real" / "inner.txt");
    const std::filesystem::path link = temp.path() / "link.txt";
    std::filesystem::create_symlink("real/inner.txt", link);

    EXPECT_EQ(writeTarget(link), file);
}

TEST(FilesTest, WriteTargetOfADanglingSymlinkIsTheMissingFile) {
    const TempDir temp;
    const std::filesystem::path link = temp.path() / "link.txt";
    std::filesystem::create_symlink("missing.txt", link);

    EXPECT_EQ(writeTarget(link), temp.path() / "missing.txt");
    EXPECT_TRUE(std::filesystem::is_symlink(link));
    EXPECT_EQ(entryCount(temp.path()), 1);
}

TEST(FilesTest, WriteTargetFollowsASymlinkedFolder) {
    const TempDir temp;
    const std::filesystem::path file = temp.write("real/file.txt", "old");
    std::filesystem::create_directory_symlink("real", temp.path() / "folder");

    EXPECT_EQ(writeTarget(temp.path() / "folder" / "file.txt"), file);
    EXPECT_EQ(writeTarget(temp.path() / "folder" / "new.txt"), temp.path() / "real" / "new.txt");
}

TEST(FilesTest, WriteTargetFollowsASymlinkThroughASymlinkedFolder) {
    const TempDir temp;
    const std::filesystem::path docs = temp.mkdir("real/docs");
    std::filesystem::create_directory_symlink("real/docs", temp.path() / "docs");
    const std::filesystem::path link = temp.path() / "link.txt";
    std::filesystem::create_symlink("docs/log.txt", link);

    EXPECT_EQ(writeTarget(link), docs / "log.txt");

    // ".." in a link counts from the real folder, not from the linked one.
    std::filesystem::create_symlink("../log.txt", docs / "up.txt");

    EXPECT_EQ(writeTarget(temp.path() / "docs" / "up.txt"), temp.path() / "real" / "log.txt");
}

TEST(FilesTest, WriteTargetIsTheFileThatWriteCreates) {
    const TempDir temp;
    temp.mkdir("real");
    std::filesystem::create_directory_symlink("real", temp.path() / "folder");
    const std::filesystem::path link = temp.path() / "link.txt";
    std::filesystem::create_symlink("folder/file.txt", link);
    const std::filesystem::path target = writeTarget(link);

    writeFileAtomically(link, "new");

    EXPECT_FALSE(std::filesystem::is_symlink(target));
    EXPECT_EQ(readFile(target), "new");
}

TEST(FilesTest, WriteTargetReportsASymlinkLoop) {
    const TempDir temp;
    const std::filesystem::path link = temp.path() / "link.txt";
    std::filesystem::create_symlink("link.txt", link);

    EXPECT_EQ(errorOf([&] { writeTarget(link); }), std::errc::too_many_symbolic_link_levels);
    EXPECT_EQ(errorOf([&] { writeTarget(link / "file.txt"); }), std::errc::too_many_symbolic_link_levels);
}

#endif

}  // namespace
}  // namespace notch
