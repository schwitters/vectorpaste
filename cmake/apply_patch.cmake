# Applies a patch to the current directory exactly once (idempotent).
# usage (working directory = source tree):
#   cmake -DGIT_EXECUTABLE=git -DPATCH_FILE=file.patch -P apply_patch.cmake
set(source_dir "${CMAKE_CURRENT_SOURCE_DIR}")
# The fetched sources may live inside another Git work tree (e.g. this
# project's build directory); stop Git from discovering it, so the patch is
# applied relative to the source tree.
get_filename_component(parent_dir "${source_dir}" DIRECTORY)
set(ENV{GIT_CEILING_DIRECTORIES} "${parent_dir}")

execute_process(
    COMMAND "${GIT_EXECUTABLE}" apply --reverse --check "${PATCH_FILE}"
    WORKING_DIRECTORY "${source_dir}"
    RESULT_VARIABLE already_applied
    OUTPUT_QUIET ERROR_QUIET)
if (already_applied EQUAL 0)
    message(STATUS "Patch already applied: ${PATCH_FILE}")
    return()
endif()

execute_process(
    COMMAND "${GIT_EXECUTABLE}" apply --whitespace=nowarn "${PATCH_FILE}"
    WORKING_DIRECTORY "${source_dir}"
    RESULT_VARIABLE apply_result)
if (NOT apply_result EQUAL 0)
    message(FATAL_ERROR "Could not apply ${PATCH_FILE} in ${source_dir}")
endif()
message(STATUS "Applied patch: ${PATCH_FILE}")
