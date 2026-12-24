#ifndef NOTCH_PROJECT_H_
#define NOTCH_PROJECT_H_

#include <filesystem>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace notch {

// The file name Discovery looks for.
constexpr std::string_view kProjectFileName = "notch.toml";

// A named task that a Project defines.
struct Target {
    std::string name;
    std::string description;                 // empty when absent
    std::vector<std::string> steps;          // at least one; `command` as a string becomes one Step
    std::filesystem::path cwd;               // relative to the Project root, normalized; empty means the root
    std::map<std::string, std::string> env;  // empty when absent
    std::vector<std::string> depends_on;     // in file order; every entry names a Target
};

// A codebase that notch manages, as declared in its Project file.
struct Project {
    std::filesystem::path file;  // absolute, normalized path of the Project file
    std::filesystem::path root;  // file.parent_path()
    std::string name;
    std::string version;                    // validated SemVer string, as written
    std::string description;                // empty when absent
    std::map<std::string, Target> targets;  // keyed and sorted by name
};

// One problem in a Project file. line and column count from 1; both are 0
// when the problem has no position in the file. file is empty when the
// problem is not about the file's contents (the file cannot be read).
struct Diagnostic {
    std::filesystem::path file;
    int line;
    int column;
    std::string message;
};

// Thrown by loadProject and withVersion. what() is the first diagnostic's text, as
// formatDiagnostic writes it.
class ProjectError : public std::runtime_error {
public:
    // Sorts diagnostics by line, then column, keeping the given order among
    // equal positions; positionless ones (0:0) come first. Throws
    // std::invalid_argument when diagnostics is empty.
    explicit ProjectError(std::vector<Diagnostic> diagnostics);

    // Every problem found, sorted by line, then column. Never empty.
    const std::vector<Diagnostic> &diagnostics() const;

private:
    std::vector<Diagnostic> diagnostics_;
};

// Formats a diagnostic as one line, without a newline:
// "<file>:<line>:<column>: <message>" when it has a position,
// "<file>: <message>" when line is 0, and "notch: <message>" when file is empty.
std::string formatDiagnostic(const Diagnostic &diagnostic);

// Discovery: searches start, then each parent folder, for kProjectFileName,
// stopping after a folder that holds .git or after the filesystem root.
// start must be absolute. Returns the absolute path of the file, or
// std::nullopt when there isn't one.
std::optional<std::filesystem::path> findProjectFile(const std::filesystem::path &start);

// Reads, parses and validates the Project file at file. Throws ProjectError
// listing every problem when the file cannot be read, does not parse, or
// breaks a rule of this spec.
Project loadProject(const std::filesystem::path &file);

// The text of a Project file with its Version changed to new_version.
//
// project_file_text is the file's whole content, byte for byte. Only the
// value of project.version changes: its whole TOML string token, quotes
// included, becomes "<new_version>" in double quotes. Every other byte is
// kept, including comments, spacing, line endings and a byte order mark.
// new_version is a valid SemVer string, so it needs no escaping. Reads and
// writes no file.
//
// Throws ProjectError when the text does not parse as TOML, or has no
// project.version that is a string. Its diagnostics have an empty file and no
// position, since the text comes without a path.
std::string withVersion(std::string_view project_file_text, std::string_view new_version);

}  // namespace notch

#endif  // NOTCH_PROJECT_H_
