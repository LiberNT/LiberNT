# SPDX-License-Identifier: GPL-2.0-or-later

add_executable(winprint_raw t_raw.c)
target_compile_features(winprint_raw PRIVATE c_std_99)
target_include_directories(winprint_raw PRIVATE
    ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/printing/processors/winprint)
add_test(NAME winprint.raw COMMAND winprint_raw)
set_tests_properties(winprint.raw PROPERTIES TIMEOUT 10)

set(ports "${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/printing/monitors/localmon/ports.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ports}")
file(READ "${ports}" source)
string(FIND "${source}" "BOOL WINAPI\nLocalmonClosePort(" start)
if(start LESS 0)
    message(FATAL_ERROR "Missing LocalmonClosePort")
endif()
string(SUBSTRING "${source}" ${start} -1 source)
string(FIND "${source}" "\n}" end)
if(end LESS 0)
    message(FATAL_ERROR "Incomplete LocalmonClosePort")
endif()
math(EXPR length "${end} + 2")
string(SUBSTRING "${source}" 0 ${length} close_port)
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/close_port.inc" CONTENT "${close_port}\n")
add_executable(winprint_close t_close.c)
target_include_directories(winprint_close PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME winprint.close COMMAND winprint_close)

add_executable(winprint_retry t_retry.c)
add_test(NAME winprint.retry COMMAND winprint_retry)

add_executable(winprint_dispatch t_dispatch.c)
target_include_directories(winprint_dispatch PRIVATE
    ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/printing/providers/localspl)
add_test(NAME winprint.dispatch COMMAND winprint_dispatch)

set(send_source "${CMAKE_CURRENT_BINARY_DIR}/sock_send.inc")
host_extract("${send_source}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/winhttp/net.c" FUNCTIONS sock_send)
add_executable(winprint_send t_send.c "${send_source}")
target_include_directories(winprint_send PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME winprint.send COMMAND winprint_send)
set_tests_properties(winprint.send PROPERTIES TIMEOUT 10)
