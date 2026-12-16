# PROJECT:     LiberNT host-native tests
# FILE:        submodules/host-tests/vfatfs/CMakeLists.txt
# PURPOSE:     VFAT file system host-native regression tests
#
# SPDX-FileCopyrightText: 2026 LiberNT
# SPDX-License-Identifier: GPL-3.0-only

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME vfatfs.truncate_status COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/truncate-status-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
endif()
