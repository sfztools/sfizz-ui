# Write the versions into a C source file, which is not touched if they have not changed
#
# Arguments:
#   OUTPUT_FILE        The file which gets written
#   SOURCE_DIR         The root directory of the project, expected to be a Git repo
#   VERSION            The number of the version, which is also its tag. The tags of the
#                      release candidates have a suffix, such as 2.0.0-rc1.
#   ENGINE_SOURCE_DIR  The same for the sfizz library, or empty if it is installed
#   ENGINE_VERSION
#
# The environment variable SFIZZ_COMMIT replaces the current commit of the project,
# for the CI which builds a temporary merge commit in the pull requests.

cmake_minimum_required(VERSION 3.21)

find_package(Git QUIET)
if(NOT GIT_FOUND)
    message("Git was not found, so the versions have no commit")
endif()

function(run_git SOURCE_DIR OUTPUT)
    execute_process(COMMAND "${GIT_EXECUTABLE}" ${ARGN}
        WORKING_DIRECTORY "${SOURCE_DIR}"
        OUTPUT_VARIABLE _output
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    set(${OUTPUT} "${_output}" PARENT_SCOPE)
endfunction()

# Add the commit to a version, unless it has its tag
function(complete_version SOURCE_DIR VERSION COMMIT OUTPUT)
    # Without its own repository, Git would find the one of a parent directory
    if(GIT_FOUND AND SOURCE_DIR AND EXISTS "${SOURCE_DIR}/.git")
        run_git("${SOURCE_DIR}" _commit "rev-parse" "--short=7" "HEAD")
        run_git("${SOURCE_DIR}" _tags "tag" "--points-at" "HEAD")
        string(REGEX REPLACE "[\r\n]+" ";" _tags "${_tags}")
        if(_commit AND COMMIT)
            string(SUBSTRING "${COMMIT}" 0 7 _commit)
        endif()
        if(_commit AND NOT VERSION IN_LIST _tags)
            string(REPLACE "." "\\." _candidate "^${VERSION}-rc[0-9]+$")
            list(FILTER _tags INCLUDE REGEX "${_candidate}")
            if(_tags)
                list(GET _tags 0 VERSION)
            else()
                string(APPEND VERSION "-dev-${_commit}")
            endif()
        endif()
    endif()
    set(${OUTPUT} "${VERSION}" PARENT_SCOPE)
endfunction()

complete_version("${SOURCE_DIR}" "${VERSION}" "$ENV{SFIZZ_COMMIT}" VERSION)
complete_version("${ENGINE_SOURCE_DIR}" "${ENGINE_VERSION}" "" ENGINE_VERSION)

file(CONFIGURE OUTPUT "${OUTPUT_FILE}" @ONLY CONTENT [[
#include "PluginVersion.h"
const char* const PluginVersion = "@VERSION@";
const char* const EngineVersion = "@ENGINE_VERSION@";
]])
