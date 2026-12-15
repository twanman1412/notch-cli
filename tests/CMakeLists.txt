include(FetchContent)

FetchContent_Declare(googletest
    URL https://github.com/google/googletest/releases/download/v1.18.0/googletest-1.18.0.tar.gz
    URL_HASH SHA256=6e3191c1455468b3fc35a417fb565c1c5071aee1b7e7f85e30cf48a98d37d8b5
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_executable(notch_tests
    cli_test.cc
    dependency_graph_test.cc
    discovery_test.cc
    project_command_test.cc
    project_loader_test.cc
    project_printer_test.cc
    project_rules_test.cc
    project_test.cc
)
target_link_libraries(notch_tests PRIVATE notch_core notch_warnings GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(notch_tests)
