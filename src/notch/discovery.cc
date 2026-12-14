#include <filesystem>
#include <optional>

#include "notch/project.h"

namespace notch {

std::optional<std::filesystem::path> findProjectFile(const std::filesystem::path & /*start*/) {
    return std::nullopt;
}

}  // namespace notch
