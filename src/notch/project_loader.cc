// notch/project.h is this file's own header. clang-format would move it
// into the project group, since its name differs from this file's.
// clang-format off
#include "notch/project.h"
// clang-format on

#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <toml++/toml.hpp>

#include "notch/dependency_graph.h"
#include "notch/project_rules.h"

namespace notch {
namespace {

// The problems found in one Project file, all about the same file.
class Problems {
public:
    explicit Problems(std::filesystem::path file)
        : file_(std::move(file)) {}

    // Records a problem at position.
    void add(const toml::source_position &position, std::string message) {
        found_.push_back(Diagnostic{file_, static_cast<int>(position.line), static_cast<int>(position.column), std::move(message)});
    }

    // Records a problem that has no position in the file.
    void addWithoutPosition(std::string message) {
        found_.push_back(Diagnostic{file_, 0, 0, std::move(message)});
    }

    bool empty() const { return found_.empty(); }

    // Moves every problem found out, to throw them.
    std::vector<Diagnostic> take() { return std::move(found_); }

private:
    std::filesystem::path file_;
    std::vector<Diagnostic> found_;
};

// The ProjectError for a file that cannot be read, named as it was passed.
ProjectError cannotRead(const std::filesystem::path &file, const std::error_code &reason) {
    return ProjectError({Diagnostic{{}, 0, 0, "cannot read " + file.string() + ": " + reason.message()}});
}

// Returns the bytes of file. Throws ProjectError when it cannot be read,
// which includes file being a folder.
std::string readFile(const std::filesystem::path &file) {
    std::error_code error;
    if (std::filesystem::is_directory(file, error)) throw cannotRead(file, std::make_error_code(std::errc::is_a_directory));

    errno = 0;
    std::ifstream stream(file, std::ios::binary);
    if (!stream) throw cannotRead(file, std::error_code(errno != 0 ? errno : EIO, std::generic_category()));

    std::string content{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    if (stream.bad()) throw cannotRead(file, std::make_error_code(std::errc::io_error));

    return content;
}

// Reports every key of table not in known as unknown in table_name.
void checkKnownKeys(const toml::table &table, std::initializer_list<std::string_view> known, std::string_view table_name, Problems &problems) {
    for (const auto &[key, node] : table) {
        const bool is_known = std::find(known.begin(), known.end(), key.str()) != known.end();
        if (!is_known) {
            problems.add(key.source().begin, "unknown key '" + std::string(key.str()) + "' in " + std::string(table_name));
        }
    }
}

// Returns the string at key in table. Returns std::nullopt when key is absent,
// or when it is not a string, which it reports.
std::optional<std::string> readString(const toml::table &table, std::string_view key, Problems &problems) {
    const toml::node *node = table.get(key);
    if (node == nullptr) return std::nullopt;

    if (const auto *value = node->as_string()) return value->get();

    problems.add(node->source().begin, std::string(key) + " must be a string");
    return std::nullopt;
}

// Reports key as missing from table_name, at table's header, when absent.
void requireKey(const toml::table &table, std::string_view key, std::string_view table_name, Problems &problems) {
    if (table.contains(key)) return;

    problems.add(table.source().begin, std::string(table_name) + " is missing required key '" + std::string(key) + "'");
}

// Reads the [project] table into project.
void readProjectTable(const toml::table &document, Project &project, Problems &problems) {
    const toml::node *node = document.get("project");
    if (node == nullptr) {
        problems.addWithoutPosition("missing required table [project]");
        return;
    }

    const toml::table *table = node->as_table();
    if (table == nullptr) {
        problems.add(node->source().begin, "project must be a table");
        return;
    }

    checkKnownKeys(*table, {"name", "version", "description"}, "[project]", problems);
    requireKey(*table, "name", "[project]", problems);
    requireKey(*table, "version", "[project]", problems);

    if (const std::optional<std::string> name = readString(*table, "name", problems)) {
        if (!isValidProjectName(*name)) {
            problems.add(table->get("name")->source().begin, "invalid project name '" + *name + "': use lowercase letters, digits, '-' and '_', starting with a letter or digit");
        }
        project.name = *name;
    }

    if (const std::optional<std::string> version = readString(*table, "version", problems)) {
        if (!isValidVersion(*version)) {
            problems.add(table->get("version")->source().begin, "invalid version '" + *version + "': expected a SemVer version such as 1.2.0");
        }
        project.version = *version;
    }

    project.description = readString(*table, "description", problems).value_or("");
}

// Returns true when node is an array, empty or holding only strings.
bool isArrayOfStrings(const toml::node &node) {
    const toml::array *array = node.as_array();
    return array != nullptr && (array->empty() || array->is_homogeneous(toml::node_type::string));
}

// Reads command into Steps. Reports a wrong type, an empty array and every
// blank Step.
std::vector<std::string> readSteps(const toml::node &command, Problems &problems) {
    constexpr std::string_view kEmpty = "command must not be empty";

    if (const auto *step = command.as_string()) {
        if (isBlankStep(step->get())) {
            problems.add(command.source().begin, std::string(kEmpty));
        }
        return {step->get()};
    }

    if (!isArrayOfStrings(command)) {
        problems.add(command.source().begin, "command must be a string or an array of strings");
        return {};
    }

    const toml::array *array = command.as_array();
    if (array->empty()) {
        problems.add(command.source().begin, std::string(kEmpty));
    }

    std::vector<std::string> steps;
    for (const toml::node &entry : *array) {
        const std::string &step = entry.as_string()->get();
        if (isBlankStep(step)) {
            problems.add(entry.source().begin, std::string(kEmpty));
        }
        steps.push_back(step);
    }

    return steps;
}

// Reads a Target's cwd, normalized. Reports a value that leaves the Project root.
std::filesystem::path readCwd(const toml::node &cwd, Problems &problems) {
    const auto *value = cwd.as_string();
    if (value == nullptr) {
        problems.add(cwd.source().begin, "cwd must be a string");
        return {};
    }

    const std::optional<std::filesystem::path> normal = normalizeCwd(value->get());
    if (!normal) {
        problems.add(cwd.source().begin, "cwd must be a relative path inside the project root");
        return {};
    }

    return *normal;
}

// Reads a Target's env. Reports a wrong type, and every bad name or value.
std::map<std::string, std::string> readEnv(const toml::node &env, Problems &problems) {
    const toml::table *table = env.as_table();
    if (table == nullptr) {
        problems.add(env.source().begin, "env must be a table of strings");
        return {};
    }

    std::map<std::string, std::string> variables;
    for (const auto &[key, node] : *table) {
        const std::string name(key.str());
        if (!isValidEnvName(name)) {
            problems.add(key.source().begin, "invalid environment variable name '" + name + "'");
        }

        if (const auto *value = node.as_string()) {
            variables[name] = value->get();
        } else {
            problems.add(node.source().begin, name + " must be a string");
        }
    }

    return variables;
}

// Reads the depends_on of the Target named target. Returns every entry, in
// file order, and adds the ones that can be part of a cycle to edges.
// Reports a wrong type, and every self, repeated or unknown Dependency.
std::vector<std::string> readDependsOn(const toml::node &depends_on, const std::string &target, const std::set<std::string> &declared, std::vector<std::string> &edges, Problems &problems) {
    if (!isArrayOfStrings(depends_on)) {
        problems.add(depends_on.source().begin, "depends_on must be an array of strings");
        return {};
    }

    const toml::array *array = depends_on.as_array();
    std::vector<std::string> entries;
    for (const toml::node &entry : *array) {
        const std::string &name = entry.as_string()->get();
        const bool repeated = std::find(entries.begin(), entries.end(), name) != entries.end();
        entries.push_back(name);

        if (name == target) {
            problems.add(entry.source().begin, "target '" + name + "' cannot depend on itself");
        } else if (repeated) {
            problems.add(entry.source().begin, "depends_on lists '" + name + "' more than once");
        } else if (!declared.contains(name)) {
            problems.add(entry.source().begin, "depends_on names unknown target '" + name + "'");
        } else {
            edges.push_back(name);
        }
    }

    return entries;
}

// Reads the targets table into project, then reports every Dependency cycle.
void readTargets(const toml::table &document, Project &project, Problems &problems) {
    const toml::node *node = document.get("targets");
    if (node == nullptr) return;

    const toml::table *targets = node->as_table();
    if (targets == nullptr) {
        problems.add(node->source().begin, "targets must be a table");
        return;
    }

    std::set<std::string> declared;
    for (const auto &[key, value] : *targets) {
        declared.emplace(key.str());
    }

    std::map<std::string, std::vector<std::string>> graph;
    std::map<std::string, toml::source_position> depends_on_positions;

    for (const auto &[key, value] : *targets) {
        const std::string name(key.str());
        if (!isValidTargetName(name)) {
            problems.add(key.source().begin, "invalid target name '" + name + "': use lowercase letters, digits, '-', '_' and ':', starting with a letter or digit");
        }

        const toml::table *table = value.as_table();
        if (table == nullptr) {
            problems.add(value.source().begin, name + " must be a table");
            continue;
        }

        const std::string table_name = "[targets." + name + "]";
        checkKnownKeys(*table, {"command", "description", "cwd", "env", "depends_on"}, table_name, problems);
        requireKey(*table, "command", table_name, problems);

        Target target;
        target.name = name;
        target.description = readString(*table, "description", problems).value_or("");
        if (const toml::node *command = table->get("command")) {
            target.steps = readSteps(*command, problems);
        }
        if (const toml::node *cwd = table->get("cwd")) {
            target.cwd = readCwd(*cwd, problems);
        }
        if (const toml::node *env = table->get("env")) {
            target.env = readEnv(*env, problems);
        }

        std::vector<std::string> &edges = graph[name];
        if (const toml::node *depends_on = table->get("depends_on")) {
            target.depends_on = readDependsOn(*depends_on, name, declared, edges, problems);
            depends_on_positions[name] = depends_on->source().begin;
        }

        project.targets[name] = std::move(target);
    }

    for (const auto &cycle : findDependencyCycles(graph)) {
        std::string path = cycle.front();
        for (auto step = std::next(cycle.begin()); step != cycle.end(); ++step) {
            path += " -> " + *step;
        }
        problems.add(depends_on_positions.at(cycle.front()), "dependency cycle: " + path);
    }
}

}  // namespace

Project loadProject(const std::filesystem::path &file) {
    const std::string content = readFile(file);

    std::error_code absolute_error;
    const std::filesystem::path absolute_file = std::filesystem::absolute(file, absolute_error);
    if (absolute_error) throw cannotRead(file, absolute_error);

    Project project;
    project.file = absolute_file.lexically_normal();
    project.root = project.file.parent_path();

    Problems problems(project.file);
    toml::table document;
    try {
        document = toml::parse(content, project.file.string());
    } catch (const toml::parse_error &error) {
        problems.add(error.source().begin, std::string(error.description()));
        throw ProjectError(problems.take());
    }

    checkKnownKeys(document, {"project", "targets"}, "the top level", problems);
    readProjectTable(document, project, problems);
    readTargets(document, project, problems);

    if (!problems.empty()) throw ProjectError(problems.take());

    return project;
}

}  // namespace notch
