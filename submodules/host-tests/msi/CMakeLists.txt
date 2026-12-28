# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Tables and transforms of installer databases
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/msi_string_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/msi/string.c
    BLOCKS "struct msistring" "}" "struct string_table" "}"
    FUNCTIONS st_find_free_entry)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/msi_table_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/msi/table.c
    FUNCTIONS table_create_new_row)
add_executable(msi_table_growth table_growth.c ${CMAKE_CURRENT_BINARY_DIR}/msi_string_code.h ${CMAKE_CURRENT_BINARY_DIR}/msi_table_code.h)
target_compile_definitions(msi_table_growth PRIVATE __LIBERNT__)
target_compile_options(msi_table_growth PRIVATE -std=gnu11 -g -O1 -Wall -fsanitize=address -fno-omit-frame-pointer)
target_link_options(msi_table_growth PRIVATE -fsanitize=address)
target_include_directories(msi_table_growth PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME msi.table_growth COMMAND msi_table_growth)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/msi_transform_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/msi/table.c
    FUNCTIONS create_key_string TransformView_add_column TransformView_delete_row)
add_executable(msi_transform_query transform_query.c ${CMAKE_CURRENT_BINARY_DIR}/msi_transform_code.h)
target_compile_definitions(msi_transform_query PRIVATE __LIBERNT__)
target_compile_options(msi_transform_query PRIVATE -std=gnu11 -g -O1 -Wall -fshort-wchar -fno-builtin -fsanitize=address -fno-omit-frame-pointer)
target_link_options(msi_transform_query PRIVATE -fsanitize=address)
target_include_directories(msi_transform_query PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME msi.transform_add_column COMMAND msi_transform_query add)
add_test(NAME msi.transform_delete_row COMMAND msi_transform_query delete)
