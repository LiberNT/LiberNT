# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Shell32 host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

find_program(HOST_TEST_CXX NAMES c++ g++ clang++)

enable_language(CXX)

host_c_test(NAME shell32.defview_strret SOURCE t_defview_strret.cpp COMPONENT shell32
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include OPTIONS -fno-access-control)
host_c_test(NAME shell32.defcontextmenu_results SOURCE t_defcontextmenu_results.cpp COMPONENT shell32
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include OPTIONS -fno-access-control)
host_c_test(NAME shell32.newmenu_results SOURCE t_newmenu_results.cpp COMPONENT shell32
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include OPTIONS -fno-access-control)
host_c_test(NAME shell32.brfolder_results SOURCE t_brfolder_results.cpp COMPONENT shell32
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include OPTIONS -fno-access-control)
