#ifndef NOTCH_TARGET_ARGUMENTS_H_
#define NOTCH_TARGET_ARGUMENTS_H_

// Internal to notch_core: puts Target arguments in the text of a Step, quoted
// for the Shell that runs it.

#include <span>
#include <string>
#include <string_view>

#include "notch/process.h"

namespace notch {

// Whether a Shell of this kind can pass argument on unchanged. Always true
// for kSh; false for kCmd when it holds '"', '%', CR or LF.
bool canPassArgument(ShellKind kind, std::string_view argument);

// step without trailing whitespace, followed by each of args, quoted for a
// Shell of this kind. Returns step unchanged when args is empty. Every
// argument must satisfy canPassArgument.
std::string appendArguments(ShellKind kind, std::string_view step, std::span<const std::string> args);

}  // namespace notch

#endif  // NOTCH_TARGET_ARGUMENTS_H_
