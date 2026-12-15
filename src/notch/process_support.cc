#include "notch/process_support.h"

#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "notch/process.h"

namespace notch {

std::vector<std::string> mergeEnvironment(std::span<const std::string>,
                                          const std::map<std::string, std::string> &,
                                          bool) {
    throw std::logic_error("not implemented: mergeEnvironment");
}

std::string windowsCommandLine(const Shell &, std::string_view) {
    throw std::logic_error("not implemented: windowsCommandLine");
}

}  // namespace notch
