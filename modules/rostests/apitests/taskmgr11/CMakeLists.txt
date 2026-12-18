
# PROJECT:     ReactOS API tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Task Manager 11 API tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

add_executable(taskmgr11_apitest
    battery.c
    button_strip.cpp
    gpu_graph.cpp
    gpu_list.c
    hardware_text.c
    performance_layout.c
    shortcuts.c
    small_layout.c
    small_screen.c
    testlist.c
    wheel_scroll.c
    ${REACTOS_SOURCE_DIR}/base/applications/taskmgr11/controls.cpp
    ${REACTOS_SOURCE_DIR}/base/applications/taskmgr11/icons.cpp
    ${REACTOS_SOURCE_DIR}/base/applications/taskmgr11/menu.cpp
    ${REACTOS_SOURCE_DIR}/base/applications/taskmgr11/render.cpp
    ${REACTOS_SOURCE_DIR}/base/applications/taskmgr11/theme.cpp)

target_include_directories(taskmgr11_apitest PRIVATE ${REACTOS_SOURCE_DIR}/base/applications/taskmgr11)
set_module_type(taskmgr11_apitest win32cui)
target_compile_definitions(taskmgr11_apitest PRIVATE UNICODE _UNICODE)
target_link_libraries(taskmgr11_apitest uuid wdmguid dx10guid cpprt)
add_dependencies(taskmgr11_apitest d3d_idl_headers)
add_importlibs(taskmgr11_apitest setupapi gdiplus uxtheme user32 gdi32 advapi32 shlwapi version msvcrt kernel32)
add_rostests_file(TARGET taskmgr11_apitest)
