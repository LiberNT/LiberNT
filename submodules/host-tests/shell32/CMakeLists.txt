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

host_extract(${CMAKE_CURRENT_BINARY_DIR}/ticket_types.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/shell32/shelldesktop/CChangeNotifyServer.h
    BLOCKS "#define DWORD_ALIGNMENT" "#define DELITICKET_MAGIC")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/ticket_create.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/shell32/changenotify.cpp
    FUNCTIONS CreateNotificationParam)
host_c_test(NAME shell32.change_ticket SOURCE t_change_ticket.c
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/ticket_types.h ${CMAKE_CURRENT_BINARY_DIR}/ticket_create.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR} DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)

set(DesktopBrowser ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/shell32/shelldesktop/CDesktopBrowser.cpp)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/desktop_icon_types.h SOURCE ${DesktopBrowser}
    BLOCKS "typedef struct _DESKTOP_WORK_AREAS" "} DESKTOP_ICON_LAYOUT;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/desktop_icon_places.h SOURCE ${DesktopBrowser}
    FUNCTIONS CollectWorkArea FindMonitor SameMonitors FindIconName FindIcon PlaceFromLayout CDesktopBrowser::_FindIconLayout
              CDesktopBrowser::_NewIconLayout CDesktopBrowser::_SaveIconLayout ReadLayoutData ReadIconLayout WriteLayoutData MergeLateLayout
              CDesktopBrowser::_StoreIconLayouts CDesktopBrowser::_LoadIconLayouts CDesktopBrowser::_ForgetMovedIcons
              CDesktopBrowser::_NoteIconPlaces FindIconMove CDesktopBrowser::_MoveIcons CDesktopBrowser::_Resize CDesktopBrowser::OnDisplayChange
              CDesktopBrowser::OnSaveState)
host_c_test(NAME shell32.desktop_icon_places SOURCE t_desktop_icon_places.cpp
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/desktop_icon_types.h ${CMAKE_CURRENT_BINARY_DIR}/desktop_icon_places.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include
             ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/atl
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE __u_char_defined _SYS_SELECT_H __timeval_defined)
