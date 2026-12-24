#include "notch/version_command.h"

#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "notch/project.h"

namespace notch {

std::string localDate() {
    throw std::logic_error("not implemented");
}

int runVersion(const Project & /*project*/, bool /*dry_run*/, std::string_view /*date*/, const FileWriter & /*write_file*/,
               std::ostream & /*out*/, std::ostream & /*err*/) {
    throw std::logic_error("not implemented");
}

}  // namespace notch
