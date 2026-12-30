#
# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build rules for the dpwsockx tests
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
#

include_directories(
    ${REACTOS_SOURCE_DIR}/dll/directx/wine/dpwsockx)

add_executable(dpwsockx_apitest OverlappedDrain.c testlist.c)
target_link_libraries(dpwsockx_apitest dxguid wine)
set_module_type(dpwsockx_apitest win32cui)
add_importlibs(dpwsockx_apitest ws2_32 msvcrt kernel32)
add_rostests_file(TARGET dpwsockx_apitest)
