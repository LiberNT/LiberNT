# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     NTFS driver host-test build configuration
# COPYRIGHT:   Copyright 2026 LiberNT

find_program(HOST_PYTHON3 NAMES python3 python)

# ntfs_create_replace_attrs compiles the attribute-replacement decision region
# extracted verbatim from the production create.c, so the test always exercises
# the current source.
if(HOST_PYTHON3)
    set(REPLACE_REGION_EXTRACTED ${CMAKE_CURRENT_BINARY_DIR}/replace_region_extracted.inc)
    add_custom_command(
        OUTPUT ${REPLACE_REGION_EXTRACTED}
        COMMAND ${HOST_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/extract_replace_region.py
                ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/create.c
                ${REPLACE_REGION_EXTRACTED}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/extract_replace_region.py
                ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/create.c
        COMMENT "Extracting the attribute-replacement decision region verbatim from create.c")

    add_executable(ntfs_create_replace_attrs
        t_create_replace_attrs.c
        ${REPLACE_REGION_EXTRACTED})
    target_include_directories(ntfs_create_replace_attrs PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    target_compile_features(ntfs_create_replace_attrs PRIVATE c_std_11)
    target_compile_options(ntfs_create_replace_attrs PRIVATE -fshort-wchar -Wall -Wno-unused-function -g
        -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(ntfs_create_replace_attrs PRIVATE -fsanitize=address,undefined)
    add_test(NAME ntfs_create_replace_attrs COMMAND ntfs_create_replace_attrs)
    set_tests_properties(ntfs_create_replace_attrs PROPERTIES TIMEOUT 20)
endif()
