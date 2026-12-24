// notch/project.h is this file's own header. clang-format would move it
// into the project group, since its name differs from this file's.
// clang-format off
#include "notch/project.h"
// clang-format on

#include <cstddef>
#include <string>
#include <string_view>

#include <toml++/toml.hpp>

namespace notch {
namespace {

// The ProjectError for a text that has no known path.
ProjectError cannotSetVersion(const std::string &reason) {
    return ProjectError({Diagnostic{{}, 0, 0, "cannot set the version: " + reason}});
}

// Returns true when byte continues a UTF-8 sequence rather than starting one.
bool isUtf8Continuation(char byte) {
    return (static_cast<unsigned char>(byte) & 0xC0) == 0x80;
}

// Returns the byte offset in text of a position toml++ reported for it. Lines
// and columns count from 1. Columns count code points, and leave out a byte
// order mark at the start of text. text is valid UTF-8, since it parsed.
std::size_t byteOffset(std::string_view text, const toml::source_position &position) {
    constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";
    std::size_t offset = text.starts_with(kByteOrderMark) ? kByteOrderMark.size() : 0;

    for (toml::source_index line = 1; line < position.line; ++line) {
        offset = text.find('\n', offset) + 1;
    }

    for (toml::source_index column = 1; column < position.column; ++column) {
        ++offset;
        while (offset < text.size() && isUtf8Continuation(text[offset])) {
            ++offset;
        }
    }

    return offset;
}

// Parses text. Throws ProjectError when it is not TOML.
toml::table parseText(std::string_view text) {
    try {
        return toml::parse(text);
    } catch (const toml::parse_error &error) {
        throw cannotSetVersion(std::string(error.description()));
    }
}

}  // namespace

std::string withVersion(std::string_view project_file_text, std::string_view new_version) {
    const toml::table document = parseText(project_file_text);
    const auto *version = document["project"]["version"].as_string();
    if (version == nullptr) throw cannotSetVersion("the Project file has no project.version string");

    const std::size_t begin = byteOffset(project_file_text, version->source().begin);
    const std::size_t end = byteOffset(project_file_text, version->source().end);

    std::string result(project_file_text.substr(0, begin));
    result += '"';
    result += new_version;
    result += '"';
    result += project_file_text.substr(end);

    return result;
}

}  // namespace notch
