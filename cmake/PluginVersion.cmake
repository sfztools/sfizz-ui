# Write the version into a C source file, which is not touched if it has not changed
#
# Arguments:
#   SOURCE_DIR   The root directory of the project, expected to be a Git repo
#   OUTPUT_FILE  The file which gets written
#   VERSION      The number of the version, which is also its tag. The tags of the
#                release candidates have a suffix, such as 2.0.0-rc1.
#
# The environment variable SFIZZ_COMMIT replaces the current commit, for the CI
# which builds a temporary merge commit in the pull requests.

cmake_minimum_required(VERSION 3.21)

find_package(Git QUIET)
if(GIT_FOUND)
    execute_process(COMMAND "${GIT_EXECUTABLE}" "rev-parse" "--short" "HEAD"
        WORKING_DIRECTORY "${SOURCE_DIR}"
        OUTPUT_VARIABLE GIT_COMMIT_ID
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    execute_process(COMMAND "${GIT_EXECUTABLE}" "tag" "--points-at" "HEAD"
        WORKING_DIRECTORY "${SOURCE_DIR}"
        OUTPUT_VARIABLE GIT_TAGS
        ERROR_QUIET)
    string(REGEX REPLACE "[\r\n]+" ";" GIT_TAGS "${GIT_TAGS}")
else()
    set(GIT_COMMIT_ID "")
    message("Git was not found, so the version has no commit")
endif()

if(GIT_COMMIT_ID AND NOT "$ENV{SFIZZ_COMMIT}" STREQUAL "")
    string(SUBSTRING "$ENV{SFIZZ_COMMIT}" 0 7 GIT_COMMIT_ID)
endif()
if(GIT_COMMIT_ID AND NOT VERSION IN_LIST GIT_TAGS)
    string(REPLACE "." "\\." _candidate "^${VERSION}-rc[0-9]+$")
    list(FILTER GIT_TAGS INCLUDE REGEX "${_candidate}")
    if(GIT_TAGS)
        list(GET GIT_TAGS 0 VERSION)
    else()
        string(APPEND VERSION "-dev-${GIT_COMMIT_ID}")
    endif()
endif()

file(CONFIGURE OUTPUT "${OUTPUT_FILE}" @ONLY CONTENT [[
#include "PluginVersion.h"
const char* const PluginVersion = "@VERSION@";
]])
