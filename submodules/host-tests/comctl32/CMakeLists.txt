# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     List view label geometry when the text metrics are unavailable
# COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>

host_extract(${CMAKE_CURRENT_BINARY_DIR}/listview_item_metrics.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/comctl32/listview.c
    FUNCTIONS LISTVIEW_GetItemMetrics)

add_executable(comctl32_listview_label
    t_listview_label.c
    ${CMAKE_CURRENT_BINARY_DIR}/listview_item_metrics.h)
target_include_directories(comctl32_listview_label PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_features(comctl32_listview_label PRIVATE c_std_99)
target_compile_options(comctl32_listview_label PRIVATE -Wall -Wextra -Werror -g -O0)

add_test(NAME comctl32.listview_label COMMAND comctl32_listview_label)
set_tests_properties(comctl32.listview_label PROPERTIES TIMEOUT 20)
