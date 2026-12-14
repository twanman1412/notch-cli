#ifndef NOTCH_PROJECT_RULES_H_
#define NOTCH_PROJECT_RULES_H_

// Internal to notch_core: the value rules of the Project file format.

#include <filesystem>
#include <optional>
#include <string_view>

namespace notch {

// Returns true when name is a valid project name: ^[a-z0-9][a-z0-9_-]*$.
bool isValidProjectName(std::string_view name);

// Returns true when name is a valid Target name: ^[a-z0-9][a-z0-9_:-]*$.
bool isValidTargetName(std::string_view name);

// Returns true when version is a SemVer 2.0.0 version, with no leading v.
bool isValidVersion(std::string_view version);

// Returns true when name is a valid environment variable name:
// ^[A-Za-z_][A-Za-z0-9_]*$.
bool isValidEnvName(std::string_view name);

// Returns true when step holds no non-whitespace character.
bool isBlankStep(std::string_view step);

// Normalizes a Target's cwd. Returns the lexically normal relative path
// (empty for "." and the like), or std::nullopt when cwd has a root
// (absolute, or a root name such as C:) or climbs above the root.
std::optional<std::filesystem::path> normalizeCwd(std::string_view cwd);

}  // namespace notch

#endif  // NOTCH_PROJECT_RULES_H_
