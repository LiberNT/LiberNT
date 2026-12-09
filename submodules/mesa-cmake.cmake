# SPDX-License-Identifier: GPL-3.0-or-later
# Common arguments for the Mesa CMake build against the ReactOS SDK.
# Homebrew's bison is keg-only; Apple's /usr/bin/bison is too old for Mesa.
set(_mesa_bison_hints)
if(CMAKE_HOST_APPLE)
    list(APPEND _mesa_bison_hints /opt/homebrew/opt/bison/bin /usr/local/opt/bison/bin)
endif()
set(_mesa_feed "${REACTOS_SOURCE_DIR}/submodules/mesa/CMakeLists.txt")
file(STRINGS "${_mesa_feed}" _mesa_interface REGEX "MESA_LIBERNT_SOURCE_DIR" LIMIT_COUNT 1)
if(NOT _mesa_interface)
    # Build directories of one source tree configure concurrently; only one may fetch the feed
    set(_mesa_feed_lock)
    if(IS_DIRECTORY "${REACTOS_SOURCE_DIR}/submodules/mesa/.git")
        set(_mesa_feed_lock "${REACTOS_SOURCE_DIR}/submodules/mesa/.git/libernt-feed-update.lock")
        file(LOCK "${_mesa_feed_lock}" TIMEOUT 1800)
        file(STRINGS "${_mesa_feed}" _mesa_interface REGEX "MESA_LIBERNT_SOURCE_DIR" LIMIT_COUNT 1)
    endif()
    if(NOT _mesa_interface)
        message(STATUS "The mesa feed predates this source tree; running scripts/feeds update mesa")
        execute_process(COMMAND sh "${REACTOS_SOURCE_DIR}/scripts/feeds" update mesa)
        file(STRINGS "${_mesa_feed}" _mesa_interface REGEX "MESA_LIBERNT_SOURCE_DIR" LIMIT_COUNT 1)
    endif()
    if(_mesa_feed_lock)
        file(LOCK "${_mesa_feed_lock}" RELEASE)
    endif()
    if(NOT _mesa_interface)
        message(FATAL_ERROR "The mesa feed in submodules/mesa predates this source tree and was not updated. "
            "Run scripts/feeds update mesa. It leaves a feed with local changes untouched: move those onto the feed's branch first.")
    endif()
endif()
set(_mesa_patch "${CMAKE_CURRENT_LIST_DIR}/mesa-pi4.patch")
find_program(MESA_GIT_EXECUTABLE git REQUIRED)
execute_process(
    COMMAND "${MESA_GIT_EXECUTABLE}" rev-parse --absolute-git-dir
    WORKING_DIRECTORY "${REACTOS_SOURCE_DIR}/submodules/mesa"
    RESULT_VARIABLE _mesa_git_status
    OUTPUT_VARIABLE _mesa_git_dir
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_VARIABLE _mesa_git_error)
if(NOT _mesa_git_status EQUAL 0)
    message(FATAL_ERROR "Cannot locate the Mesa feed's Git directory: ${_mesa_git_error}")
endif()
file(LOCK "${_mesa_git_dir}/libernt-pi4-patch.lock" TIMEOUT 1800)
execute_process(
    COMMAND "${MESA_GIT_EXECUTABLE}" apply --reverse --check "${_mesa_patch}"
    WORKING_DIRECTORY "${REACTOS_SOURCE_DIR}/submodules/mesa"
    RESULT_VARIABLE _mesa_patch_applied
    OUTPUT_QUIET ERROR_QUIET)
if(NOT _mesa_patch_applied EQUAL 0)
    execute_process(
        COMMAND "${MESA_GIT_EXECUTABLE}" apply "${_mesa_patch}"
        WORKING_DIRECTORY "${REACTOS_SOURCE_DIR}/submodules/mesa"
        RESULT_VARIABLE _mesa_patch_status
        ERROR_VARIABLE _mesa_patch_error)
    if(NOT _mesa_patch_status EQUAL 0)
        message(FATAL_ERROR "Failed to apply ${_mesa_patch}; resolve the Mesa feed changes first: ${_mesa_patch_error}")
    endif()
endif()
file(LOCK "${_mesa_git_dir}/libernt-pi4-patch.lock" RELEASE)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_mesa_patch}")
find_program(MESA_BISON NAMES bison HINTS ${_mesa_bison_hints} REQUIRED)
find_program(MESA_FLEX NAMES flex REQUIRED)
find_program(MESA_NINJA NAMES ninja REQUIRED)
find_program(MESA_PYTHON NAMES python3 python REQUIRED)
set(MESA_CMAKE_ARGS
    -DCMAKE_TOOLCHAIN_FILE:FILEPATH=${REACTOS_SOURCE_DIR}/submodules/reactos-sdk.cmake
    -DCMAKE_MAKE_PROGRAM:FILEPATH=${MESA_NINJA}
    -DCMAKE_BUILD_TYPE:STRING=Release
    -DREACTOS_CLANG_LLVM_MINGW_ROOT:PATH=${REACTOS_CLANG_LLVM_MINGW_ROOT}
    -DMESA_LIBERNT_SDK:BOOL=ON
    -DPython3_EXECUTABLE:FILEPATH=${MESA_PYTHON}
    -DBISON_EXECUTABLE:FILEPATH=${MESA_BISON}
    -DFLEX_EXECUTABLE:FILEPATH=${MESA_FLEX})
