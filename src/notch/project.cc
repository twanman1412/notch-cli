#include "notch/project.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace notch {
namespace {

// Sorts diagnostics in place by line, then column, keeping the given order
// among equal positions, and returns the first one formatted. Throws
// std::invalid_argument when diagnostics is empty.
std::string sortAndFormatFirst(std::vector<Diagnostic> &diagnostics) {
    if (diagnostics.empty()) throw std::invalid_argument("ProjectError needs at least one diagnostic");

    std::stable_sort(diagnostics.begin(), diagnostics.end(), [](const Diagnostic &a, const Diagnostic &b) {
        if (a.line != b.line) return a.line < b.line;

        return a.column < b.column;
    });

    return formatDiagnostic(diagnostics.front());
}

}  // namespace

// The base is initialized before diagnostics_, so the parameter is sorted
// before it is moved.
ProjectError::ProjectError(std::vector<Diagnostic> diagnostics)
    : std::runtime_error(sortAndFormatFirst(diagnostics)), diagnostics_(std::move(diagnostics)) {
}

const std::vector<Diagnostic> &ProjectError::diagnostics() const {
    return diagnostics_;
}

std::string formatDiagnostic(const Diagnostic &diagnostic) {
    if (diagnostic.file.empty()) return "notch: " + diagnostic.message;
    if (diagnostic.line == 0) return diagnostic.file.string() + ": " + diagnostic.message;

    return diagnostic.file.string() + ":" + std::to_string(diagnostic.line) + ":" + std::to_string(diagnostic.column) + ": " + diagnostic.message;
}

}  // namespace notch
