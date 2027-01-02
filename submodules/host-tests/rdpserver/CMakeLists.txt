# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     RDP server session broker host tests
# COPYRIGHT:   Copyright 2026 LiberNT

# broker.c uses no FreeRDP header, so its test does not need the FreeRDP payload that the rdpserver target waits for
host_c_test(NAME rdpserver.connect_console SOURCE t_connect_console.c COMPONENT services
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/subsys)
host_c_test(NAME rdpserver.display_interface SOURCE t_display_interface.c COMPONENT rdpserver DEFINES _POSIX_C_SOURCE=200809L WINPR_CRT_H)

add_executable(rdpserver_bitmap_rect rdpserver_bitmap_rect.c)
target_include_directories(rdpserver_bitmap_rect PRIVATE "${REACTOS_HOST_SOURCE_ROOT}/base/services/rdpserver")
target_compile_options(rdpserver_bitmap_rect PRIVATE -Wall -Wextra -Werror)
add_test(NAME rdpserver.bitmap_rect COMMAND rdpserver_bitmap_rect)

# Exercise the actual bitmap send loop with a recording update callback.
set(bitmap_source "${REACTOS_HOST_SOURCE_ROOT}/base/services/rdpserver/rdpserver.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${bitmap_source}")
file(READ "${bitmap_source}" bitmap_code)
function(bitmap_section first last output)
    string(FIND "${bitmap_code}" "${first}" begin)
    string(FIND "${bitmap_code}" "${last}" end)
    if(begin LESS 0 OR end LESS_EQUAL begin)
        message(FATAL_ERROR "Cannot extract ${first} from ${bitmap_source}")
    endif()
    math(EXPR length "${end} - ${begin}")
    string(SUBSTRING "${bitmap_code}" ${begin} ${length} section)
    set(${output} "${section}" PARENT_SCOPE)
endfunction()
bitmap_section("static BOOL TileChanged(" "static BOOL ComposeMove(" changed_code)
bitmap_section("static BOOL FlushBitmapRects(" "static BOOL CaptureConsole(" send_code)
configure_file(bitmap_send.c.in bitmap_send.c @ONLY)
add_executable(rdpserver_bitmap_send "${CMAKE_CURRENT_BINARY_DIR}/bitmap_send.c")
target_include_directories(rdpserver_bitmap_send PRIVATE "${REACTOS_HOST_SOURCE_ROOT}/base/services/rdpserver")
target_compile_options(rdpserver_bitmap_send PRIVATE -Wall -Wextra -Werror)
add_test(NAME rdpserver.bitmap_send COMMAND rdpserver_bitmap_send)
