#include "notch/runner.h"

#include <cstddef>
#include <ostream>
#include <span>
#include <string>

#include "notch/cli.h"
#include "notch/process.h"
#include "notch/project.h"

namespace notch {
namespace {

// Runs every Step of target in order, stopping at the first that does not
// exit 0 and writing its failure line to log. Returns kExitOk,
// kExitTargetFailed or kExitInterrupted.
int runTarget(const Project &project, const Target &target, const Shell &shell, std::ostream &log) {
    const std::string failed = "notch: target '" + target.name + "' failed: ";

    for (std::size_t index = 0; index < target.steps.size(); ++index) {
        const std::string &step = target.steps[index];
        const std::size_t number = index + 1;

        log << "> " << target.name << ": " << step << '\n'
            << std::flush;

        StepResult result{StepResult::End::kExited, 0};
        try {
            result = runStep(shell, step, project.root / target.cwd, target.env);
        } catch (const StepStartError &error) {
            log << failed << "cannot run step " << number << ": " << error.what() << '\n'
                << std::flush;
            return kExitTargetFailed;
        }

        switch (result.end) {
            case StepResult::End::kExited:
                if (result.code == 0) break;

                log << failed << "step " << number << " exited with " << result.code << '\n'
                    << std::flush;
                return kExitTargetFailed;
            case StepResult::End::kSignaled:
                log << failed << "step " << number << " was killed by signal " << result.code << '\n'
                    << std::flush;
                return kExitTargetFailed;
            case StepResult::End::kInterrupted:
                log << "notch: interrupted\n"
                    << std::flush;
                return kExitInterrupted;
        }
    }

    return kExitOk;
}

}  // namespace

int runTargets(const Project &project, std::span<const std::string> targets,
               std::span<const std::string> /*args*/, const Shell &shell, std::ostream &log) {
    for (const std::string &name : runOrder(project, targets)) {
        const int code = runTarget(project, project.targets.at(name), shell, log);
        if (code != kExitOk) return code;
    }

    return kExitOk;
}

}  // namespace notch
