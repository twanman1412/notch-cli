#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "notch/project.h"
#include "notch/runner.h"

namespace notch {

std::vector<std::string> runOrder(const Project &, std::span<const std::string>) {
    throw std::logic_error("not implemented: runOrder");
}

}  // namespace notch
