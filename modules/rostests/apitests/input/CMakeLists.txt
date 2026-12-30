#
# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build rules for the input tests
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
#

list(APPEND SOURCE
    DeleteLoops.c
    ${LIBERNT_SOURCE_DIR}/dll/cpl/input/layout_list.c
    layout_or_tip.c
    tip_profile.c
    testlist.c)

add_executable(input_apitest ${SOURCE})
target_link_libraries(input_apitest wine uuid)
target_include_directories(input_apitest PRIVATE
    ${LIBERNT_SOURCE_DIR}/dll/cpl/input)
set_module_type(input_apitest win32cui)
add_importlibs(input_apitest ole32 oleaut32 advapi32 user32 msvcrt kernel32)
add_rostests_file(TARGET input_apitest)
