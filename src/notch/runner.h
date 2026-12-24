#ifndef NOTCH_RUNNER_H_
#define NOTCH_RUNNER_H_

#include <ostream>
#include <span>
#include <string>
#include <vector>

#include "notch/process.h"
#include "notch/project.h"

namespace notch {

// The Run order for running targets: each Target's Dependencies, depth-first
// in depends_on order, before the Target itself; the named Targets in the
// order given; every Target at most once. Every name in targets must be a
// key of project.targets.
std::vector<std::string> runOrder(const Project &project, std::span<const std::string> targets);

// Runs every Target in runOrder(project, targets), each of its Steps in order
// through shell, in project.root / target.cwd, with target.env merged into
// notch's environment. Writes the echo and failure lines of spec 0002 to log.
//
// args are the Target arguments. When args isn't empty, targets must hold
// exactly one name, and that Target's last Step runs with them. Its
// Dependencies and earlier Steps never get them.
//
// Returns kExitOk, kExitTargetFailed or kExitInterrupted. A Step that runStep
// can't run is logged and returned as kExitTargetFailed, so nothing escapes
// but std::bad_alloc.
int runTargets(const Project &project, std::span<const std::string> targets,
               std::span<const std::string> args, const Shell &shell, std::ostream &log);

}  // namespace notch

#endif  // NOTCH_RUNNER_H_
