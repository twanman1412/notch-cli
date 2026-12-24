// notch/project.h is this file's own header. clang-format would move it
// into the project group, since its name differs from this file's.
// clang-format off
#include "notch/project.h"
// clang-format on

#include <stdexcept>
#include <string>
#include <string_view>

namespace notch {

std::string withVersion(std::string_view /*project_file_text*/, std::string_view /*new_version*/) {
    throw std::logic_error("not implemented");
}

}  // namespace notch
