#include "notch/files.h"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>

namespace notch {

std::string readFile(const std::filesystem::path & /*file*/) {
    throw std::logic_error("not implemented");
}

void writeFileAtomically(const std::filesystem::path & /*file*/, std::string_view /*content*/) {
    throw std::logic_error("not implemented");
}

}  // namespace notch
