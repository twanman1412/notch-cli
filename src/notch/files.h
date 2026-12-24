#ifndef NOTCH_FILES_H_
#define NOTCH_FILES_H_

#include <filesystem>
#include <string>
#include <string_view>

namespace notch {

// The whole content of file, byte for byte, without newline translation.
// Throws std::system_error when it can't be read; code().message() is the
// reason, and code() equals std::errc::no_such_file_or_directory when file
// doesn't exist.
std::string readFile(const std::filesystem::path &file);

// Makes content the whole content of file, byte for byte, creating file when
// it doesn't exist. Its folder must exist.
//
// The content goes to a temporary file in the same folder, which is then
// renamed over file, so file never holds part of it. A symlink is followed:
// the file it leads to is replaced and the link stays. An existing file keeps
// its permissions; a read-only file is replaced too.
//
// Throws std::system_error when it can't be written, also when file is a
// folder; code().message() is the reason. file is then as it was before, and
// no temporary file is left behind.
void writeFileAtomically(const std::filesystem::path &file, std::string_view content);

// The file that writeFileAtomically(file, ...) replaces or creates: file with
// every symlink followed, also those in its folders, as an absolute path
// without "." or "..". A relative file starts at the current folder.
//
// The result may not exist, as for a new file or a symlink that leads to a
// missing one. Its folder may not exist either; the missing part of the path
// is then kept as it is. Nothing is created or changed.
//
// Throws std::system_error when a link or folder can't be read, also when
// links form a loop; code().message() is the reason.
std::filesystem::path writeTarget(const std::filesystem::path &file);

}  // namespace notch

#endif  // NOTCH_FILES_H_
