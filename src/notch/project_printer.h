#ifndef NOTCH_PROJECT_PRINTER_H_
#define NOTCH_PROJECT_PRINTER_H_

// Internal to notch_core: the `notch project` report.

#include <ostream>

#include "notch/project.h"

namespace notch {

// Writes the `notch project` report for project to out, in the spec's format.
void printProject(const Project &project, std::ostream &out);

}  // namespace notch

#endif  // NOTCH_PROJECT_PRINTER_H_
