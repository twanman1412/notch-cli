// notch/versioning.h is this file's own header. clang-format would move it
// into the project group, since its name differs from this file's.
// clang-format off
#include "notch/versioning.h"
// clang-format on

#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace notch {

std::string changelogSection(std::string_view /*version*/, std::string_view /*date*/,
                             std::span<const ConventionalCommit> /*commits*/) {
    throw std::logic_error("not implemented");
}

std::string insertChangelogSection(const std::optional<std::string> & /*existing*/, std::string_view /*section*/) {
    throw std::logic_error("not implemented");
}

}  // namespace notch
