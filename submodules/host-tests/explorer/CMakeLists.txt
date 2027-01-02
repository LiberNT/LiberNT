# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Shell taskbar host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

enable_language(CXX)

set(atl INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
    DEFINES _ATL_NO_EXCEPTIONS)

foreach(Name traywnd_nccalcsize display_work_area plasma_shadow_teardown trayclock_minute plasma_date)
    host_c_test(NAME explorer.${Name} SOURCE t_${Name}.cpp COMPONENT explorer ${atl} OPTIONS -fno-access-control)
endforeach()
host_c_test(NAME explorer.full_screen_taskbars SOURCE t_full_screen_taskbars.cpp SOURCES fullscreendesktop.cpp
    COMPONENT explorer DEFINES _ATL_NO_EXCEPTIONS OPTIONS -fno-access-control
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
             ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32)

set(shell COMPONENT shell32 ${atl} UNICODE _UNICODE)
host_c_test(NAME windows_storage.association SOURCE t_association.cpp ${shell} OPTIONS -fno-access-control
    CASES lifetime progid command)
host_c_test(NAME windows_storage.link_error_mode SOURCE t_link_error_mode.cpp ${shell} LIBS pthread
    CASES overlap extension exits)
host_c_test(NAME windows_storage.link_lengths SOURCE t_link_lengths.cpp
    SOURCES ../shelllink/guids.c ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shlwapi/clist.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/uuid/undoc.c
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE _WINSOCKAPI_ _WINSOCK2API_
    OPTIONS -fno-access-control -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address
    CASES relative folder string label volume blocks valid load)
host_c_test(NAME windows_storage.desktop_folder SOURCE t_desktop_folder.cpp ${shell} OPTIONS -fno-access-control
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32/folders)
host_c_test(NAME windows_storage.drive_enum SOURCE t_drive_enum.cpp ${shell} OPTIONS -fno-access-control)
host_c_test(NAME windows_storage.pidl_oom SOURCE t_pidl_oom.c COMPONENT shell32
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32/wine ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32)
host_c_test(NAME shell32.format_enum SOURCE t_format_enum.cpp ${shell})
host_c_test(NAME shell32.findcomputer_activation SOURCE t_shellfind.cpp ${shell})

host_c_test(NAME explorer.volume_capture SOURCE t_volume_capture.cpp COMPONENT explorer ${atl})

add_executable(systemsettings_network_rows t_network_rows.cpp)
add_test(NAME systemsettings.network_rows COMMAND systemsettings_network_rows)

host_c_test(NAME explorer.tray_icon_alpha SOURCE t_tray_icon_alpha.c)

host_c_test(NAME explorer.pinned_program SOURCE t_pinned_program.cpp COMPONENT explorer
            SOURCES ../shelllink/guids.c
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
            DEFINES _ATL_NO_EXCEPTIONS _WINSOCKAPI_ _WINSOCK2API_
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
