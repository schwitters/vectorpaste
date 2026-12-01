FetchContent_Declare(googletest
    URL "https://github.com/google/googletest/archive/refs/tags/v1.17.0.tar.gz"
    URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM
    EXCLUDE_FROM_ALL
    FIND_PACKAGE_ARGS NAMES GTest)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)  # match the MSVC runtime of the project
FetchContent_MakeAvailable(googletest)
include(GoogleTest)

# --- unit tests -----------------------------------------------------------------
add_executable(unlimited_svg_unit_tests
    api_messages_test.cc
    config_test.cc
    image_decoder_test.cc
    image_ops_test.cc
    quality_metrics_test.cc
    svg_evaluator_test.cc
    text_stream_test.cc)
target_link_libraries(unlimited_svg_unit_tests PRIVATE unlimited_svg_core GTest::gtest_main)
unlimited_svg_set_warnings(unlimited_svg_unit_tests)
gtest_discover_tests(unlimited_svg_unit_tests DISCOVERY_MODE PRE_TEST)

# --- smoke tests of the executable (no model needed) ----------------------------
set(server $<TARGET_FILE:unlimited-svg-server>)

add_test(NAME smoke.help COMMAND ${server} --help)
set_tests_properties(smoke.help PROPERTIES PASS_REGULAR_EXPRESSION "UNLIMITED_SVG_MODEL")

add_test(NAME smoke.unknown_option COMMAND ${server} --no-such-option)
set_tests_properties(smoke.unknown_option PROPERTIES WILL_FAIL TRUE)

add_test(NAME smoke.missing_model COMMAND ${server})
set_tests_properties(smoke.missing_model PROPERTIES
    PASS_REGULAR_EXPRESSION "no language model given")

add_test(NAME smoke.model_file_not_found
    COMMAND ${server} --model does-not-exist.gguf --mmproj does-not-exist.gguf)
set_tests_properties(smoke.model_file_not_found PROPERTIES
    PASS_REGULAR_EXPRESSION "language model not found")

add_test(NAME smoke.invalid_port COMMAND ${server} -m a.gguf --mmproj b.gguf --port 70000)
set_tests_properties(smoke.invalid_port PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid value '70000' for --port")
