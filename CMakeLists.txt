cmake_minimum_required(VERSION 3.28)
project(unlimited-svg-server LANGUAGES C CXX)

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(UNLIMITED_SVG_STATIC "Link llama.cpp statically into a single executable" ON)
option(UNLIMITED_SVG_BUILD_TESTS "Build unit and smoke tests" ON)
option(UNLIMITED_SVG_BUILD_LLAMA_TOOLS "Also build llama.cpp tools such as llama-quantize" OFF)

if (UNLIMITED_SVG_STATIC)
    set(BUILD_SHARED_LIBS OFF)
    if (MINGW)
        set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -static")
        # avoid a dependency on libgomp-1.dll; ggml has its own thread pool
        set(GGML_OPENMP OFF CACHE BOOL "" FORCE)
    endif()
endif()

# All executables (and DLLs, if any) end up in build/bin[/<Config>].
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# --- third-party dependencies -------------------------------------------------
# FetchContent downloads pinned versions (SYSTEM: their headers do not
# trigger the project's warnings). nlohmann_json, cpp-httplib and
# GoogleTest are taken from find_package() first, so a vcpkg toolchain
# (or any other package manager) can provide them instead.
include(FetchContent)
find_package(Git REQUIRED)

# llama.cpp needs project-specific patches (see patches/), so it is always
# fetched. Use -DFETCHCONTENT_SOURCE_DIR_LLAMA_CPP=<dir> for a local,
# already patched checkout.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/patches/LLAMA_CPP_COMMIT" LLAMA_CPP_COMMIT)
string(STRIP "${LLAMA_CPP_COMMIT}" LLAMA_CPP_COMMIT)
set(LLAMA_CPP_PATCH "${CMAKE_CURRENT_SOURCE_DIR}/patches/llama.cpp-unlimited-svg.patch")
FetchContent_Declare(llama_cpp
    URL "https://github.com/ggml-org/llama.cpp/archive/${LLAMA_CPP_COMMIT}.tar.gz"
    URL_HASH SHA256=47317dadf48953126b5bc8026815288f11b2d732cdc56be43cfe96c8b69ed28a
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    PATCH_COMMAND "${CMAKE_COMMAND}" "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
                  "-DPATCH_FILE=${LLAMA_CPP_PATCH}"
                  -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/apply_patch.cmake"
    SYSTEM
    EXCLUDE_FROM_ALL)

# llama.cpp: only the core libraries and libmtmd
set(LLAMA_BUILD_COMMON   ${UNLIMITED_SVG_BUILD_LLAMA_TOOLS} CACHE BOOL "" FORCE)
set(LLAMA_BUILD_TOOLS    ${UNLIMITED_SVG_BUILD_LLAMA_TOOLS} CACHE BOOL "" FORCE)
set(LLAMA_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_TESTS    OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_SERVER   OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_APP      OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_MTMD     ON  CACHE BOOL "" FORCE)
set(LLAMA_OPENSSL        OFF CACHE BOOL "" FORCE)
set(MTMD_VIDEO           OFF CACHE BOOL "" FORCE)

FetchContent_Declare(nlohmann_json
    URL "https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz"
    URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM
    EXCLUDE_FROM_ALL
    FIND_PACKAGE_ARGS 3.11 CONFIG)

# plain HTTP only: no TLS, no compression
set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_ZLIB_IF_AVAILABLE    OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_BROTLI_IF_AVAILABLE  OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_ZSTD_IF_AVAILABLE    OFF CACHE BOOL "" FORCE)
FetchContent_Declare(httplib
    URL "https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.69.0.tar.gz"
    URL_HASH SHA256=b3c60c5bc4c86dfa5b84281229d31c5ac975bc1b99707104fa912f9982e342f1
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM
    EXCLUDE_FROM_ALL
    FIND_PACKAGE_ARGS CONFIG)

# SVG renderer for the quality evaluation (MIT, bundles plutovg)
set(LUNASVG_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(lunasvg
    URL "https://github.com/sammycage/lunasvg/archive/refs/tags/v3.5.0.tar.gz"
    URL_HASH SHA256=1abf1472ee6c4d19797916e8cc3c2e4b628e0d81178ffac60bdb0d457e32c690
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM
    EXCLUDE_FROM_ALL
    FIND_PACKAGE_ARGS 3.0 CONFIG)

FetchContent_MakeAvailable(llama_cpp nlohmann_json httplib lunasvg)

# --- embedded web UI ------------------------------------------------------------
set(WEB_INDEX "${CMAKE_CURRENT_SOURCE_DIR}/web/index.html")
set(WEB_HEADER "${CMAKE_CURRENT_BINARY_DIR}/generated/web_index.h")
add_custom_command(
    OUTPUT  "${WEB_HEADER}"
    COMMAND "${CMAKE_COMMAND}" "-DIN=${WEB_INDEX}" "-DOUT=${WEB_HEADER}" -DNAME=kWebIndexHtml
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake"
    DEPENDS "${WEB_INDEX}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake"
    COMMENT "Embedding web/index.html")

# --- project targets ----------------------------------------------------------
function(unlimited_svg_set_warnings target)
    if (MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
    endif()
    if (WIN32)
        target_compile_definitions(${target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
    endif()
endfunction()

# Logic without llama.cpp dependencies; linked by the server and the tests.
add_library(unlimited_svg_core STATIC
    src/api_messages.cc
    src/config.cc
    src/conversion_types.cc
    src/image_decoder.cc
    src/image_ops.cc
    src/logging.cc
    src/quality_metrics.cc
    src/svg_evaluator.cc
    src/svg_rasterizer.cc
    src/text_stream.cc)
target_include_directories(unlimited_svg_core PUBLIC src)
target_compile_features(unlimited_svg_core PUBLIC cxx_std_20)
target_link_libraries(unlimited_svg_core PUBLIC nlohmann_json::nlohmann_json PRIVATE lunasvg::lunasvg)
# stb_image.h comes with llama.cpp (vendor/stb); included as a system header so
# its internal warnings do not drown the project's own.
get_target_property(STB_INCLUDE_DIRS vendor::stb INTERFACE_INCLUDE_DIRECTORIES)
target_include_directories(unlimited_svg_core SYSTEM PRIVATE ${STB_INCLUDE_DIRS})
unlimited_svg_set_warnings(unlimited_svg_core)

add_executable(unlimited-svg-server
    src/main.cc
    src/http_server.cc
    src/svg_engine.cc
    "${WEB_HEADER}")
target_include_directories(unlimited-svg-server PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(unlimited-svg-server PRIVATE unlimited_svg_core llama mtmd httplib::httplib)
if (WIN32)
    target_link_libraries(unlimited-svg-server PRIVATE ws2_32)
endif()
unlimited_svg_set_warnings(unlimited-svg-server)

# --- tests --------------------------------------------------------------------
if (UNLIMITED_SVG_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
