#include "notch/target_arguments.h"

#include <span>
#include <string>
#include <string_view>

#include "notch/process.h"

namespace notch {

// Stub: refuses nothing yet.
bool canPassArgument(ShellKind /*kind*/, std::string_view /*argument*/) {
    return true;
}

// Stub: neither trims step nor quotes args yet, so it is right only for
// arguments that stay bare.
std::string appendArguments(ShellKind /*kind*/, std::string_view step, std::span<const std::string> args) {
    std::string text(step);
    for (const std::string &argument : args) {
        text += ' ';
        text += argument;
    }

    return text;
}

}  // namespace notch
