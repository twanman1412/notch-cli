#include "notch/runner.h"

#include <ostream>
#include <span>
#include <stdexcept>
#include <string>

#include "notch/process.h"
#include "notch/project.h"

namespace notch {

int runTargets(const Project &, std::span<const std::string>, const Shell &, std::ostream &) {
    throw std::logic_error("not implemented: runTargets");
}

}  // namespace notch
