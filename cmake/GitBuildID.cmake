# Generate the Git Build ID information into a C source file
# This does not overwrite the file if the contents are up-to-date.
#
# Arguments:
#   SOURCE_DIR   The root directory of the project, expected to be a Git repo
#   OUTPUT_FILE  The file which gets written
#   PREFIX       An optional prefix for the constant names
#   VERSION      The number of the version, which is also its tag
#
# The environment variable SFIZZ_COMMIT replaces the current commit, for the CI
# which builds a temporary merge commit in the pull requests.

cmake_minimum_required(VERSION 3.19)

get_filename_component(OUTPUT_NAME "${OUTPUT_FILE}" NAME)
get_filename_component(OUTPUT_DIR "${OUTPUT_FILE}" DIRECTORY)

message("(Git Build ID) Generating ${OUTPUT_NAME}")

find_package(Git QUIET)

file(MAKE_DIRECTORY "${OUTPUT_DIR}")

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
    message("(Git Build ID) Error: could not find Git")
endif()

if(GIT_COMMIT_ID AND NOT "$ENV{SFIZZ_COMMIT}" STREQUAL "")
    string(SUBSTRING "$ENV{SFIZZ_COMMIT}" 0 7 GIT_COMMIT_ID)
endif()
if(GIT_COMMIT_ID AND NOT VERSION IN_LIST GIT_TAGS)
    string(APPEND VERSION "-dev-${GIT_COMMIT_ID}")
endif()

file(WRITE "${OUTPUT_FILE}.temp"
    "#include \"PluginGitBuildId.h\"\n"
    "const char* ${PREFIX}GitBuildId = \"${GIT_COMMIT_ID}\";\n"
    "const char* const ${PREFIX}Version = \"${VERSION}\";\n")
execute_process(COMMAND "${CMAKE_COMMAND}" "-E" "copy_if_different" "${OUTPUT_FILE}.temp" "${OUTPUT_FILE}")
file(REMOVE "${OUTPUT_FILE}.temp")
