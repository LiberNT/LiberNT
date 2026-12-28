
# PROJECT:     ReactOS API tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Task Manager API tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

add_executable(taskmgr_apitest
    battery.c
    button_strip.cpp
    explorer_restart.c
    gpu_graph.cpp
    gpu_list.c
    hardware_text.c
    launch.c
    performance_layout.c
    shell_restart.c
    shortcuts.c
    small_layout.c
    small_screen.c
    testlist.c
    tray_icon.c
    wheel_scroll.c
    ${REACTOS_SOURCE_DIR}/base/applications/taskmgr/controls.cpp
    ${REACTOS_SOURCE_DIR}/base/applications/taskmgr/icons.cpp
    ${REACTOS_SOURCE_DIR}/base/applications/taskmgr/menu.cpp
    ${REACTOS_SOURCE_DIR}/base/applications/taskmgr/render.cpp
    ${REACTOS_SOURCE_DIR}/base/applications/taskmgr/theme.cpp)

target_include_directories(taskmgr_apitest PRIVATE ${REACTOS_SOURCE_DIR}/base/applications/taskmgr)
set_module_type(taskmgr_apitest win32cui)
target_compile_definitions(taskmgr_apitest PRIVATE UNICODE _UNICODE)
target_link_libraries(taskmgr_apitest uuid wdmguid dx10guid cpprt)
add_dependencies(taskmgr_apitest d3d_idl_headers)
add_importlibs(taskmgr_apitest setupapi gdiplus uxtheme ole32 oleaut32 shell32 user32 gdi32 advapi32 shlwapi version msvcrt kernel32)
add_rostests_file(TARGET taskmgr_apitest)
