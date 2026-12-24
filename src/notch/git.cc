#include "notch/git.h"

#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace notch {

std::filesystem::path findGit() {
    throw std::logic_error("not implemented");
}

void requireWorkTree(const std::filesystem::path & /*git*/, const std::filesystem::path & /*root*/) {
    throw std::logic_error("not implemented");
}

void requireCommits(const std::filesystem::path & /*git*/, const std::filesystem::path & /*root*/) {
    throw std::logic_error("not implemented");
}

bool tagNamesCommit(const std::filesystem::path & /*git*/, const std::filesystem::path & /*root*/, std::string_view /*tag*/) {
    throw std::logic_error("not implemented");
}

std::vector<Commit> commitsSince(const std::filesystem::path & /*git*/, const std::filesystem::path & /*root*/,
                                 const std::optional<std::string> & /*since*/) {
    throw std::logic_error("not implemented");
}

}  // namespace notch
