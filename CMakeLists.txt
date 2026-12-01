cmake_minimum_required(VERSION 3.21)
project(unlimited-svg-server LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(LLAMA_CPP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/llama.cpp" CACHE PATH "llama.cpp source tree (with patches/ applied)")

# ON: one self-contained executable (llama/ggml/mtmd linked statically)
option(USVG_STATIC "link llama.cpp statically into a single executable" ON)
if (USVG_STATIC)
    set(BUILD_SHARED_LIBS OFF)
    if (MINGW)
        set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -static")
        set(GGML_OPENMP OFF CACHE BOOL "" FORCE) # avoid libgomp-1.dll, ggml has its own threadpool
    endif()
endif()

# all binaries (and DLLs, if any) in build/bin[/<Config>]
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# llama.cpp: only the core libs + libmtmd, no tools/examples/tests/server
set(LLAMA_BUILD_COMMON   OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_TOOLS    OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_TESTS    OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_SERVER   OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_APP      OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_MTMD     ON  CACHE BOOL "" FORCE)
set(LLAMA_OPENSSL        OFF CACHE BOOL "" FORCE)
set(MTMD_VIDEO           OFF CACHE BOOL "" FORCE)
add_subdirectory(${LLAMA_CPP_DIR} llama.cpp EXCLUDE_FROM_ALL)

# cpp-httplib is vendored by llama.cpp but only added together with "common"
add_subdirectory(${LLAMA_CPP_DIR}/vendor/cpp-httplib cpp-httplib EXCLUDE_FROM_ALL)

# embed web/index.html into the binary
set(WEB_INDEX "${CMAKE_CURRENT_SOURCE_DIR}/web/index.html")
set(WEB_HEADER "${CMAKE_CURRENT_BINARY_DIR}/generated/web_index.h")
add_custom_command(
    OUTPUT  ${WEB_HEADER}
    COMMAND ${CMAKE_COMMAND} -DIN=${WEB_INDEX} -DOUT=${WEB_HEADER} -DNAME=web_index_html
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${WEB_INDEX} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    COMMENT "Embedding web/index.html")

add_executable(unlimited-svg-server src/main.cpp ${WEB_HEADER})
target_include_directories(unlimited-svg-server PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(unlimited-svg-server PRIVATE llama mtmd cpp-httplib vendor::nlohmann vendor::stb)
target_include_directories(unlimited-svg-server PRIVATE ${LLAMA_CPP_DIR}/vendor/cpp-httplib)
if (WIN32)
    target_link_libraries(unlimited-svg-server PRIVATE ws2_32)
    target_compile_definitions(unlimited-svg-server PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()
