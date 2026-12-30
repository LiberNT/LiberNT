# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise the Device Manager tree view double-click handler
# COPYRIGHT:   Copyright 2026 LiberNT

enable_language(CXX)
get_filename_component(root "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(source "${root}/dll/win32/devmgr/devmgmt")
host_extract(hit_test.inc SOURCE "${root}/sdk/include/psdk/commctrl.h"
    BLOCKS "  typedef struct tagTVHITTESTINFO" "#define TVHT_ONITEMSTATEICON")
host_extract(node.inc SOURCE "${source}/Node.h"
    BLOCKS "    LPWSTR GetDeviceId(" "    bool HasProperties(")
host_extract(view.inc SOURCE "${source}/DeviceView.h"
    BLOCKS "    LRESULT OnDoubleClick(" "        )" "    VOID Refresh(" "    VOID SetFocus(")
host_extract(double_click.inc SOURCE "${source}/DeviceView.cpp"
    FUNCTIONS CDeviceView::OnDoubleClick CDeviceView::DisplayPropertySheet)
add_executable(devmgr_double_click t_double_click.cpp hit_test.inc node.inc view.inc double_click.inc)
target_compile_features(devmgr_double_click PRIVATE cxx_std_11)
target_include_directories(devmgr_double_click PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${HOSTWDK_DIR}/include")
target_compile_options(devmgr_double_click PRIVATE -Wall -Werror)
add_test(NAME devmgr.double_click COMMAND devmgr_double_click)

if(CMAKE_HOST_WIN32)
    host_extract(selection.inc SOURCE "${source}/DeviceView.cpp"
        FUNCTIONS CDeviceView::GetSelectedNode CDeviceView::GetNode)
    add_executable(devmgr_tree t_tree.cpp selection.inc)
    add_dependencies(devmgr_tree devmgr_double_click)
    target_compile_features(devmgr_tree PRIVATE cxx_std_11)
    target_compile_options(devmgr_tree PRIVATE -Wall -Werror)
    target_compile_definitions(devmgr_tree PRIVATE UNICODE _UNICODE)
    target_include_directories(devmgr_tree PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${HOSTWDK_DIR}/include")
    target_link_libraries(devmgr_tree PRIVATE comctl32 user32 uxtheme)
    add_test(NAME devmgr.tree COMMAND devmgr_tree)
endif()
