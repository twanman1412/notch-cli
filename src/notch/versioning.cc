#include "notch/versioning.h"

#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace notch {

std::optional<ConventionalCommit> parseConventionalCommit(const Commit & /*commit*/) {
    throw std::logic_error("not implemented");
}

Bump bumpFor(const ConventionalCommit & /*commit*/) {
    throw std::logic_error("not implemented");
}

std::string nextVersion(std::string_view /*version*/, Bump /*bump*/) {
    throw std::logic_error("not implemented");
}

std::string versionTag(std::string_view /*version*/) {
    throw std::logic_error("not implemented");
}

}  // namespace notch
