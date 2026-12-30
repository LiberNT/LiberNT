# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
# PURPOSE:     Check that the version is the number of the latest release tag
# COPYRIGHT:   Copyright 2026 LiberNT
#
# cmake -DWORK=<scratch directory> -P version_from_tag.cmake, run from the root of the source tree

cmake_minimum_required(VERSION 3.17)
find_package(Git REQUIRED)
set(CHECKS 0)
set(FAILURES 0)

function(git Directory)
    execute_process(COMMAND "${GIT_EXECUTABLE}" -c user.name=test -c user.email=test@invalid
        -c commit.gpgsign=false -c tag.gpgsign=false ${ARGN}
        WORKING_DIRECTORY "${Directory}" OUTPUT_QUIET ERROR_VARIABLE Error RESULT_VARIABLE Result)
    if(NOT Result EQUAL 0)
        message(FATAL_ERROR "git ${ARGN} failed: ${Error}")
    endif()
endfunction()

function(generate Source Output)
    set(LIBERNT_SOURCE_DIR "${Source}")
    set(LIBERNT_BINARY_DIR "${WORK}/out")
    set(WINARCH arm64)
    include("${CMAKE_SOURCE_DIR}/sdk/include/libernt/version.cmake")
    file(READ "${WORK}/out/sdk/include/libernt/buildno.h" Header)
    string(REGEX MATCH "KERNEL_VERSION_STR +\"([^\"]*)\"" Match "${Header}")
    set(${Output} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

macro(check Name Source Expected)
    generate("${Source}" Version)
    math(EXPR CHECKS "${CHECKS} + 1")
    if(NOT Version STREQUAL "${Expected}")
        math(EXPR FAILURES "${FAILURES} + 1")
        message("${Name}: expected ${Expected}, got ${Version}")
    endif()
endmacro()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/origin" "${WORK}/plain")
git("${WORK}/origin" init -q)
git("${WORK}/origin" commit -q --allow-empty -m one)
git("${WORK}/origin" tag release-9)
git("${WORK}/origin" tag release-10)
git("${WORK}/origin" tag release-11-test)
git("${WORK}/origin" tag other-99)
check("highest release tag" "${WORK}/origin" "10-arm64-dev")

git("${WORK}/origin" commit -q --allow-empty -m two)
git("${WORK}/origin" tag release-100)
check("new release tag" "${WORK}/origin" "100-arm64-dev")

git("${WORK}" clone -q --depth 1 --no-tags "file://${WORK}/origin" shallow)
check("shallow clone without tags" "${WORK}/shallow" "100-arm64-dev")

git("${WORK}/shallow" remote remove origin)
check("no tag anywhere" "${WORK}/shallow" "0-arm64-dev")
check("no repository" "${WORK}/plain" "0-arm64-dev")

file(REMOVE_RECURSE "${WORK}")
message("${CHECKS} checks, ${FAILURES} failures")
if(FAILURES)
    message(FATAL_ERROR "The version does not follow the release tags")
endif()
