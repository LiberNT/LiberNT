#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the shell32 host tests
COPYRIGHT:   Copyright 2026 LiberNT
]=]

enable_language(CXX)

# winsock2.h declares these itself; the C library of the host must not
host_c_test(NAME shell32.icon_lock SOURCE t_icon_lock.cpp
    INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/atl ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/shell32
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE __u_char_defined _SYS_SELECT_H __timeval_defined
    OPTIONS -fno-access-control)

host_c_test(NAME shell32.background_icons SOURCE t_background_icons.cpp
    INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/atl ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/shell32
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE __u_char_defined _SYS_SELECT_H __timeval_defined)

host_c_test(NAME shell32.defview_strret SOURCE t_defview_strret.cpp COMPONENT shell32
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include OPTIONS -fno-access-control)

host_c_test(NAME shell32.defcontextmenu_results SOURCE t_defcontextmenu_results.cpp COMPONENT shell32
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include OPTIONS -fno-access-control)

host_c_test(NAME shell32.newmenu_results SOURCE t_newmenu_results.cpp COMPONENT shell32
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include OPTIONS -fno-access-control)

host_c_test(NAME shell32.brfolder_results SOURCE t_brfolder_results.cpp COMPONENT shell32
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include OPTIONS -fno-access-control)
