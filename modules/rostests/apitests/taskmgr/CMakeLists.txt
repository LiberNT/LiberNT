
# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Task Manager API tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

add_executable(taskmgr_apitest
    ${REACTOS_SOURCE_DIR}/base/applications/taskmgr/graphctl.c
    cpuhistory.c
    graphcontrol.c
    testlist.c)

target_compile_definitions(taskmgr_apitest PRIVATE UNICODE _UNICODE)

target_include_directories(taskmgr_apitest PRIVATE ${REACTOS_SOURCE_DIR}/base/applications/taskmgr)
set_module_type(taskmgr_apitest win32cui)
add_importlibs(taskmgr_apitest advapi32 user32 gdi32 msvcrt kernel32)
add_rostests_file(TARGET taskmgr_apitest)
