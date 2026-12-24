#include "notch/files.h"

#include <cerrno>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace notch {
namespace {

// As many symlinks as Linux follows in one path.
constexpr int kMaxSymlinks = 40;

// Any write permission. On Windows a file without one has the read-only
// attribute.
constexpr std::filesystem::perms kAnyWrite = std::filesystem::perms::owner_write | std::filesystem::perms::group_write | std::filesystem::perms::others_write;

// The reason a file stream just failed. The streams don't report one, but the
// C library calls below them set errno, which must be 0 beforehand.
std::error_code streamError() {
    return {errno != 0 ? errno : EIO, std::generic_category()};
}

// The path that file leads to when its last component is a symlink, else file
// itself. The result may not exist. Throws std::system_error when a link can't
// be read, or when there are too many.
std::filesystem::path followSymlinks(std::filesystem::path file) {
    for (int followed = 0; followed <= kMaxSymlinks; ++followed) {
        std::error_code error;
        const std::filesystem::file_status status = std::filesystem::symlink_status(file, error);
        if (status.type() == std::filesystem::file_type::none) throw std::system_error(error);
        if (!std::filesystem::is_symlink(status)) return file;

        const std::filesystem::path target = std::filesystem::read_symlink(file, error);
        if (error) throw std::system_error(error);

        // An absolute target replaces the whole path.
        file = file.parent_path() / target;
    }

    throw std::system_error(std::make_error_code(std::errc::too_many_symbolic_link_levels));
}

// A path in folder that no other file has: its name holds 64 random bits.
std::filesystem::path uniquePath(const std::filesystem::path &folder) {
    std::random_device random;
    return folder / (".notch-" + std::to_string(random()) + "-" + std::to_string(random()) + ".tmp");
}

// Renames from over to, replacing it when it exists.
void renameOver(const std::filesystem::path &from, const std::filesystem::path &to, std::error_code &error) {
    std::filesystem::rename(from, to, error);

#ifdef _WIN32
    // Windows doesn't replace a file that has the read-only attribute.
    if (!error) return;

    std::error_code ignored;
    const std::filesystem::file_status status = std::filesystem::status(to, ignored);
    const bool read_only = std::filesystem::exists(status) && (status.permissions() & kAnyWrite) == std::filesystem::perms::none;
    if (!read_only) return;

    std::filesystem::permissions(to, kAnyWrite, std::filesystem::perm_options::add, ignored);
    std::filesystem::rename(from, to, error);
    if (error) {
        std::filesystem::permissions(to, status.permissions(), ignored);
    }
#endif
}

// A file that is removed on destruction, unless it was renamed.
class TemporaryFile {
public:
    // Only names the file; the caller creates it.
    explicit TemporaryFile(std::filesystem::path path)
        : path_(std::move(path)) {}

    TemporaryFile(const TemporaryFile &) = delete;
    TemporaryFile &operator=(const TemporaryFile &) = delete;

    ~TemporaryFile() {
        if (renamed_) return;

        // Windows may refuse to remove a file that has the read-only attribute.
        std::error_code ignored;
        std::filesystem::permissions(path_, kAnyWrite, std::filesystem::perm_options::add, ignored);
        std::filesystem::remove(path_, ignored);
    }

    const std::filesystem::path &path() const { return path_; }

    // Renames the file over target. Throws std::system_error when it can't.
    void renameTo(const std::filesystem::path &target) {
        std::error_code error;
        renameOver(path_, target, error);
        if (error) throw std::system_error(error);

        renamed_ = true;
    }

private:
    std::filesystem::path path_;
    bool renamed_ = false;
};

}  // namespace

std::string readFile(const std::filesystem::path &file) {
    std::error_code error;
    if (std::filesystem::is_directory(file, error)) throw std::system_error(std::make_error_code(std::errc::is_a_directory));

    errno = 0;
    std::ifstream stream(file, std::ios::binary);
    if (!stream) throw std::system_error(streamError());

    std::string content{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    if (stream.bad()) throw std::system_error(std::make_error_code(std::errc::io_error));

    return content;
}

void writeFileAtomically(const std::filesystem::path &file, std::string_view content) {
    const std::filesystem::path target = followSymlinks(file);

    std::error_code error;
    const std::filesystem::file_status status = std::filesystem::status(target, error);
    if (status.type() == std::filesystem::file_type::none) throw std::system_error(error);
    if (std::filesystem::is_directory(status)) throw std::system_error(std::make_error_code(std::errc::is_a_directory));

    TemporaryFile temporary(uniquePath(target.parent_path()));

    errno = 0;
    std::ofstream stream(temporary.path(), std::ios::binary);
    if (!stream) throw std::system_error(streamError());

    // Before the content goes in, so nobody can read it who couldn't before.
    if (std::filesystem::exists(status)) {
        std::filesystem::permissions(temporary.path(), status.permissions(), error);
        if (error) throw std::system_error(error);
    }

    errno = 0;
    stream.write(content.data(), static_cast<std::streamsize>(content.size()));
    stream.close();
    if (!stream) throw std::system_error(streamError());

    temporary.renameTo(target);
}

std::filesystem::path writeTarget(const std::filesystem::path &file) {
    const std::filesystem::path target = followSymlinks(std::filesystem::absolute(file));

    // Only the folders can still hold symlinks.
    return std::filesystem::weakly_canonical(target);
}

}  // namespace notch
