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

set(clock "${CMAKE_CURRENT_BINARY_DIR}/tray_update.h")
set(calendar "${CMAKE_CURRENT_BINARY_DIR}/plasma_cells.h")
set(refresh "${CMAKE_CURRENT_BINARY_DIR}/plasma_update.h")
set(shell_dir "${REACTOS_HOST_SOURCE_ROOT}/base/shell/explorer")
host_extract("${clock}" SOURCE "${shell_dir}/trayclock.cpp" BLOCKS "VOID CTrayClockWnd::Update()" "}")
host_extract("${calendar}" SOURCE "${shell_dir}/plasmaclock.cpp"
    BLOCKS "    BOOL CellEnabled(" "    }" "    INT DecadeYear(" "    }" "    BYTE CellHighlight(" "    }")
host_extract("${refresh}" SOURCE "${shell_dir}/plasmaclock.cpp" FUNCTIONS PlasmaClock_UpdateDate?)
add_executable(explorer_plasma_date t_plasma_date.cpp "${clock}" "${calendar}" "${refresh}")
target_include_directories(explorer_plasma_date PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME explorer.plasma_date COMMAND explorer_plasma_date)

function(ticket_fragment output path begin end)
    set(source "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/shell32/${path}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" text)
    string(FIND "${text}" "${begin}" first)
    if(first LESS 0)
        message(FATAL_ERROR "Cannot locate ${begin} in ${source}")
    endif()
    string(SUBSTRING "${text}" ${first} -1 text)
    string(FIND "${text}" "${end}" last)
    if(last LESS 0)
        message(FATAL_ERROR "Cannot locate the end of ${begin} in ${source}")
    endif()
    string(LENGTH "${end}" length)
    math(EXPR length "${last} + ${length}")
    string(SUBSTRING "${text}" 0 ${length} fragment)
    set(${output} "${fragment}" PARENT_SCOPE)
endfunction()

ticket_fragment(layout shelldesktop/CChangeNotifyServer.h "#define DWORD_ALIGNMENT(" "} DELITICKET, *LPDELITICKET;")
ticket_fragment(magic shelldesktop/CChangeNotifyServer.h "#define DELITICKET_MAGIC " "\n")
ticket_fragment(create changenotify.cpp "static HANDLE\nCreateNotificationParam(" "\n}\n")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ticket_layout.h" CONTENT "${layout}\n${magic}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/create_notification_param.h" CONTENT "${create}")

add_executable(explorer_notification_ticket t_notification_ticket.cpp)
target_include_directories(explorer_notification_ticket PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_features(explorer_notification_ticket PRIVATE cxx_std_17)
target_compile_options(explorer_notification_ticket PRIVATE -Wall -Wextra)
add_test(NAME explorer.notification_ticket COMMAND explorer_notification_ticket)
