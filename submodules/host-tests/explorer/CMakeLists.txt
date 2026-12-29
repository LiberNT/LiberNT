# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Shell taskbar host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

find_program(HOST_TEST_CXX NAMES c++ g++ clang++)

enable_language(CXX)

host_c_test(NAME explorer.traywnd_nccalcsize SOURCE t_traywnd_nccalcsize.cpp COMPONENT explorer
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/atl
            DEFINES _ATL_NO_EXCEPTIONS
            OPTIONS -fno-access-control)

host_c_test(NAME explorer.traywnd_message SOURCE t_traywnd_message.cpp COMPONENT explorer
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/atl
            DEFINES _ATL_NO_EXCEPTIONS
            OPTIONS -fno-access-control)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/about_memory.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/shell32/wine/shell32_main.c
    BLOCKS "                    WCHAR szBuf" "                    SetDlgItemTextW(hWnd, IDC_ABOUT_PHYSMEM,")
host_c_test(NAME shell32.about_memory SOURCE t_about_memory.c
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/about_memory.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR} DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)

host_c_test(NAME explorer.plasma_shadow_teardown SOURCE t_plasma_shadow_teardown.cpp COMPONENT explorer
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/atl
            DEFINES _ATL_NO_EXCEPTIONS
            OPTIONS -fno-access-control)

host_c_test(NAME explorer.trayclock_minute SOURCE t_trayclock_minute.cpp COMPONENT explorer
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/atl
            DEFINES _ATL_NO_EXCEPTIONS
            OPTIONS -fno-access-control)

add_executable(systemsettings_network_rows t_network_rows.cpp)
add_test(NAME systemsettings.network_rows COMMAND systemsettings_network_rows)

add_executable(explorer_tray_icon_alpha t_tray_icon_alpha.c)
target_include_directories(explorer_tray_icon_alpha PRIVATE ${REACTOS_HOST_SOURCE_ROOT})
target_compile_options(explorer_tray_icon_alpha PRIVATE -Wall -Wextra -Werror)
add_test(NAME explorer.tray_icon_alpha COMMAND explorer_tray_icon_alpha)
