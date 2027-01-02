# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that each CMake preset keeps the output tree that configure.sh sets up
# COPYRIGHT:   Copyright 2026 LiberNT
#
# cmake -DPRESETS=<CMakePresets.json> -DNINJA=<ninja> -DWORK=<scratch directory> -P cmake_presets.cmake

cmake_minimum_required(VERSION 3.20)
set(CHECKS 0)
set(FAILURES 0)

macro(check Name)
    math(EXPR CHECKS "${CHECKS} + 1")
    if(NOT (${ARGN}))
        math(EXPR FAILURES "${FAILURES} + 1")
        message("${Name}")
    endif()
endmacro()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
configure_file("${PRESETS}" "${WORK}/CMakePresets.json" COPYONLY)
file(WRITE "${WORK}/CMakeLists.txt" "cmake_minimum_required(VERSION 3.17)\nproject(presets NONE)\n")
file(WRITE "${WORK}/toolchain-clang.cmake" "set(CMAKE_SYSTEM_NAME Windows)\n")
file(WRITE "${WORK}/toolchain-gcc.cmake" "set(CMAKE_SYSTEM_NAME Windows)\n")

set(Expected "")
foreach(Compiler Clang GCC)
    string(TOLOWER "${Compiler}" Toolchain)
    foreach(Arch amd64 i386 arm64 riscv64)
        if(Compiler STREQUAL "GCC" AND Arch STREQUAL "riscv64")
            continue()
        endif()
        foreach(Type Debug Release)
            string(TOLOWER "${Type}" Suffix)
            set(Preset "${Compiler}-${Arch}-${Suffix}")
            set(Build "${WORK}/output-${Preset}")
            list(APPEND Expected "${Preset}")
            file(MAKE_DIRECTORY "${Build}")
            execute_process(
                COMMAND "${CMAKE_COMMAND}" -G Ninja "-DCMAKE_MAKE_PROGRAM:FILEPATH=${NINJA}"
                    "-DCMAKE_TOOLCHAIN_FILE:FILEPATH=toolchain-${Toolchain}.cmake" "-DARCH:STRING=${Arch}"
                    "-DCMAKE_BUILD_TYPE:STRING=${Type}" "${WORK}"
                WORKING_DIRECTORY "${Build}" OUTPUT_QUIET ERROR_VARIABLE Error RESULT_VARIABLE Result)
            if(NOT Result EQUAL 0)
                message(FATAL_ERROR "${Preset}: the reference configure failed: ${Error}")
            endif()
            file(READ "${Build}/CMakeCache.txt" Before)
            file(REMOVE "${Build}/build.ninja")

            execute_process(COMMAND "${CMAKE_COMMAND}" --preset "${Preset}"
                WORKING_DIRECTORY "${WORK}" OUTPUT_QUIET ERROR_VARIABLE Error RESULT_VARIABLE Result)
            file(READ "${Build}/CMakeCache.txt" After)
            string(REGEX REPLACE "\n//[^\n]*" "" Before "${Before}")
            string(REGEX REPLACE "\n//[^\n]*" "" After "${After}")
            check("${Preset}: the preset failed: ${Error}" Result EQUAL 0)
            check("${Preset}: the preset did not configure ${Build}" EXISTS "${Build}/build.ninja")
            check("${Preset}: the preset changed a value in the CMake cache" After STREQUAL Before)
        endforeach()
    endforeach()
endforeach()

file(READ "${PRESETS}" Json)
string(JSON Count LENGTH "${Json}" configurePresets)
math(EXPR Last "${Count} - 1")
set(Visible "")
foreach(Index RANGE ${Last})
    string(JSON Hidden ERROR_VARIABLE Missing GET "${Json}" configurePresets ${Index} hidden)
    if(NOT Hidden STREQUAL "ON")
        string(JSON Name GET "${Json}" configurePresets ${Index} name)
        list(APPEND Visible "${Name}")
    endif()
endforeach()
check("expected the presets ${Expected}, got ${Visible}" Visible STREQUAL Expected)

file(REMOVE_RECURSE "${WORK}")
message("${CHECKS} checks, ${FAILURES} failures")
if(FAILURES)
    message(FATAL_ERROR "The CMake presets do not match configure.sh")
endif()
