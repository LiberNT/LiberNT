# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
# PURPOSE:     Check incremental SDK library exports after removing the export directory
# COPYRIGHT:   Copyright 2026 LiberNT

cmake_minimum_required(VERSION 3.16)

function(run)
    execute_process(COMMAND ${ARGV} RESULT_VARIABLE Result)
    if(NOT Result STREQUAL "0")
        message(FATAL_ERROR "Command failed (${Result}): ${ARGV}")
    endif()
endfunction()

set(Work "${CMAKE_CURRENT_BINARY_DIR}/sdk-export")
set(Build "${Work}/build")
set(Archive "${Build}/sdk/probe.a")
file(MAKE_DIRECTORY "${Work}")
file(WRITE "${Work}/probe.c" "int probe(void) { return 42; }\n")
file(WRITE "${Work}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.16)
project(ExportTest C)
include("${MACROS}")
add_library(probe STATIC probe.c)
set_target_properties(probe PROPERTIES PREFIX "" SUFFIX ".a")
export_sdk_libraries(export_probe "${CMAKE_BINARY_DIR}/sdk" LIBRARIES probe)
]=])

run("${CMAKE_COMMAND}" -S "${Work}" -B "${Build}" -G Ninja
    "-DCMAKE_MAKE_PROGRAM=${NINJA}" "-DCMAKE_AR=${ARCHIVER}" "-DMACROS=${MACROS}")
run("${NINJA}" -C "${Build}" export_probe)
execute_process(COMMAND "${ARCHIVER}" t "${Archive}" RESULT_VARIABLE Result
                OUTPUT_VARIABLE Members OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT Result STREQUAL "0" OR NOT Members OR Members MATCHES "\n")
    message(FATAL_ERROR "Expected one object in the exported library")
endif()
file(SHA256 "${Archive}" Original)

# No commands should run while the export and its inputs are unchanged.
file(SHA256 "${Build}/.ninja_log" Before)
run("${NINJA}" -C "${Build}" export_probe)
file(SHA256 "${Build}/.ninja_log" After)
if(NOT Before STREQUAL After)
    message(FATAL_ERROR "The unchanged export ran build commands")
endif()

file(REMOVE_RECURSE "${Build}/sdk")
run("${NINJA}" -C "${Build}" export_probe)
if(NOT EXISTS "${Archive}")
    message(FATAL_ERROR "The SDK library was not restored")
endif()
file(SHA256 "${Archive}" Restored)
if(NOT Original STREQUAL Restored)
    message(FATAL_ERROR "The restored SDK library has different contents")
endif()
