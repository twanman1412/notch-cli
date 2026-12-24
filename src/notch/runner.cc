#include "notch/runner.h"

#include <cstddef>
#include <ostream>
#include <span>
#include <string>

#include "notch/cli.h"
#include "notch/process.h"
#include "notch/project.h"
#include "notch/target_arguments.h"

namespace notch {
namespace {

// Runs every Step of target in order, the last one with args, stopping at the
// first that does not exit 0 and writing its failure line to log. Returns
// kExitOk, kExitTargetFailed or kExitInterrupted.
int runTarget(const Project &project, const Target &target, std::span<const std::string> args,
              const Shell &shell, std::ostream &log) {
    const std::string failed = "notch: target '" + target.name + "' failed: ";

    for (std::size_t index = 0; index < target.steps.size(); ++index) {
        const std::size_t number = index + 1;
        const bool is_last = number == target.steps.size();
        const std::string step = is_last ? appendArguments(shell.kind, target.steps[index], args) : target.steps[index];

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
               std::span<const std::string> args, const Shell &shell, std::ostream &log) {
    for (const std::string &name : runOrder(project, targets)) {
        const bool gets_args = !args.empty() && name == targets.front();
        const std::span<const std::string> target_args = gets_args ? args : std::span<const std::string>{};

        const int code = runTarget(project, project.targets.at(name), target_args, shell, log);
        if (code != kExitOk) return code;
    }

    return kExitOk;
}

}  // namespace notch
