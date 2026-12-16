# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Shell taskbar host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

enable_language(CXX)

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
