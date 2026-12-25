#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the shell32 host tests
COPYRIGHT:   Copyright 2026 LiberNT
]=]

enable_language(CXX)

host_c_test(NAME shell32.icon_lock SOURCE t_icon_lock.cpp
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE
    OPTIONS -fno-access-control)

host_c_test(NAME shell32.background_icons SOURCE t_background_icons.cpp
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE)

host_c_test(NAME shell32.netstate SOURCE t_netstate.c)

host_c_test(NAME shell32.watcher SOURCE t_watcher.cpp
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE
    OPTIONS -fno-access-control)

host_c_test(NAME shell32.change_ticket SOURCE t_change_ticket.cpp COMPONENT shell32
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE OPTIONS -fno-access-control)

host_c_test(NAME shell32.desktop_icon_places SOURCE t_desktop_icon_places.cpp COMPONENT shell32
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE OPTIONS -fno-access-control)
