# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     route command tests
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>

add_executable(route_apitest
    adaptersort.c
    testlist.c)

target_include_directories(route_apitest PRIVATE ${REACTOS_SOURCE_DIR}/base/applications/network/route)
target_link_libraries(route_apitest wine ${PSEH_LIB})
set_module_type(route_apitest win32cui)
add_importlibs(route_apitest msvcrt kernel32)
add_rostests_file(TARGET route_apitest)
