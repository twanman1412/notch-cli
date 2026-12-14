#include <filesystem>

#include "notch/project.h"

namespace notch {

Project loadProject(const std::filesystem::path & /*file*/) {
    throw ProjectError({Diagnostic{{}, 0, 0, "not implemented"}});
}

}  // namespace notch
