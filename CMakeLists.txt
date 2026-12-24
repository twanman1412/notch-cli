cmake_minimum_required(VERSION 3.25)

# package.json is the single source of the version: nx release bumps it.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/package.json" NOTCH_PACKAGE_JSON)
string(JSON NOTCH_VERSION GET "${NOTCH_PACKAGE_JSON}" version)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS package.json)

project(notch VERSION ${NOTCH_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(NOTCH_BUILD_TESTS "Build the tests" ${PROJECT_IS_TOP_LEVEL})
option(NOTCH_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(NOTCH_STATIC_RUNTIME "Link the C++ runtime statically, for portable release binaries" OFF)

if(NOTCH_STATIC_RUNTIME AND MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_library(notch_warnings INTERFACE)
if(MSVC)
    target_compile_options(notch_warnings INTERFACE /W4 /permissive- $<$<BOOL:${NOTCH_WARNINGS_AS_ERRORS}>:/WX>)
else()
    target_compile_options(notch_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion $<$<BOOL:${NOTCH_WARNINGS_AS_ERRORS}>:-Werror>)
endif()

include(FetchContent)

# toml++ parses the Project file (ADR 0001). It is header-only; SYSTEM keeps
# its headers out of our warnings.
FetchContent_Declare(tomlplusplus
    URL https://github.com/marzer/tomlplusplus/archive/refs/tags/v3.5.1.tar.gz
    URL_HASH SHA256=4821c769370a6489b6a37814f16f3769eee0f2e733a5c129d5d99e2515a95c2b
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM
)
FetchContent_MakeAvailable(tomlplusplus)

configure_file(src/notch/version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/notch/version.h" @ONLY)

add_library(notch_core STATIC
    src/notch/changelog.cc
    src/notch/cli.cc
    src/notch/dependency_graph.cc
    src/notch/discovery.cc
    src/notch/files.cc
    src/notch/git.cc
    src/notch/project.cc
    src/notch/project_loader.cc
    src/notch/project_printer.cc
    src/notch/project_rules.cc
    src/notch/project_version.cc
    src/notch/process_support.cc
    src/notch/run_order.cc
    src/notch/runner.cc
    src/notch/version_command.cc
    src/notch/versioning.cc
)
if(WIN32)
    target_sources(notch_core PRIVATE src/notch/process_windows.cc)
else()
    target_sources(notch_core PRIVATE src/notch/process_posix.cc)
endif()
target_include_directories(notch_core PUBLIC src "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_features(notch_core PUBLIC cxx_std_20)
target_link_libraries(notch_core PRIVATE notch_warnings tomlplusplus::tomlplusplus)

add_executable(notch src/main.cc)
target_link_libraries(notch PRIVATE notch_core notch_warnings)
if(NOTCH_STATIC_RUNTIME AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_link_options(notch PRIVATE -static-libstdc++ -static-libgcc)
endif()

install(TARGETS notch RUNTIME DESTINATION bin)

if(NOTCH_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
