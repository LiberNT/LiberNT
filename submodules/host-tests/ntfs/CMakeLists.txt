# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     NTFS cache coherence and paging write interleavings
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>

find_package(Python3 QUIET COMPONENTS Interpreter)
find_program(NTFS_TEST_CXX NAMES c++ clang++ g++)
if(Python3_Interpreter_FOUND AND NTFS_TEST_CXX)
    foreach(test read-ahead paging-write writeback-order)
        add_test(NAME ntfs.${test} COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/${test}-test.py
                 --root ${REACTOS_HOST_SOURCE_ROOT} --cxx ${NTFS_TEST_CXX})
    endforeach()
endif()
