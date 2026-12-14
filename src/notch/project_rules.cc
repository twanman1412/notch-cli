#include "notch/project_rules.h"

#include <filesystem>
#include <optional>
#include <string_view>

namespace notch {

bool isValidProjectName(std::string_view /*name*/) {
    return false;
}

bool isValidTargetName(std::string_view /*name*/) {
    return false;
}

bool isValidVersion(std::string_view /*version*/) {
    return false;
}

bool isValidEnvName(std::string_view /*name*/) {
    return false;
}

bool isBlankStep(std::string_view /*step*/) {
    return false;
}

std::optional<std::filesystem::path> normalizeCwd(std::string_view /*cwd*/) {
    return std::nullopt;
}

}  // namespace notch
