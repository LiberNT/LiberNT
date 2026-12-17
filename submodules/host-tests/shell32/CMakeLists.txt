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
# The socket headers collide with those of the host
host_c_test(NAME shell32.copy_move_menu SOURCE t_copy_move_menu.cpp
    SOURCES ../shelllink/guids.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/uuid/undoc.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
             ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32 ${LIBERNT_HOST_SOURCE_ROOT}/base/shell/shellframe
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE _WINSOCKAPI_ _WINSOCK2API_
    OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)

host_c_test(NAME shell32.default_context_menu SOURCE t_default_context_menu.cpp
    SOURCES ../shelllink/guids.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/uuid/undoc.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
             ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32 ${LIBERNT_HOST_SOURCE_ROOT}/base/shell/shellframe
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE _WINSOCKAPI_ _WINSOCK2API_
    OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)

host_c_test(NAME shell32.data_object SOURCE t_data_object.cpp
    SOURCES ../shelllink/guids.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/uuid/undoc.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
             ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE _WINSOCKAPI_ _WINSOCK2API_
    OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)

host_c_test(NAME shell32.change_ticket SOURCE t_change_ticket.cpp COMPONENT shell32
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE OPTIONS -fno-access-control)

host_c_test(NAME shell32.desktop_icon_places SOURCE t_desktop_icon_places.cpp COMPONENT shell32
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE OPTIONS -fno-access-control)

host_c_test(NAME shell32.class_creation SOURCE t_class_creation.c SOURCES ../shelllink/guids.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32 ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32/wine
             ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
    DEFINES _WINSOCKAPI_ _WINSOCK2API_ UNICODE _UNICODE)

host_c_test(NAME shell32.defview_strret SOURCE t_defview_strret.cpp COMPONENT shell32
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include OPTIONS -fno-access-control)

host_c_test(NAME shell32.newmenu_results SOURCE t_newmenu_results.cpp COMPONENT shell32
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include OPTIONS -fno-access-control)

host_c_test(NAME shell32.brfolder_results SOURCE t_brfolder_results.cpp COMPONENT shell32
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include OPTIONS -fno-access-control)
