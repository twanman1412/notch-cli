#include <filesystem>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>

#include "notch/process.h"

namespace notch {

Shell findShell() {
    throw std::logic_error("not implemented: findShell");
}

StepResult runStep(const Shell &, std::string_view, const std::filesystem::path &,
                   const std::map<std::string, std::string> &) {
    throw std::logic_error("not implemented: runStep");
}

}  // namespace notch
