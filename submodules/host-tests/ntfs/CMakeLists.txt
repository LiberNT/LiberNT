# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     NTFS driver host-test build configuration
# COPYRIGHT:   Copyright 2026 LiberNT

find_program(HOST_PYTHON3 NAMES python3 python)

# ntfs_set_disposition compiles NtfsSetDisposition extracted verbatim from the
# production fileinfo.c, so the test always exercises the current source.
if(HOST_PYTHON3)
    set(SETDISPOSITION_EXTRACTED ${CMAKE_CURRENT_BINARY_DIR}/setdisposition_extracted.inc)
    add_custom_command(
        OUTPUT ${SETDISPOSITION_EXTRACTED}
        COMMAND ${HOST_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/extract_setdisposition.py
                ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/fileinfo.c
                ${SETDISPOSITION_EXTRACTED}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/extract_setdisposition.py
                ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/fileinfo.c
        COMMENT "Extracting NtfsSetDisposition verbatim from fileinfo.c")

    add_executable(ntfs_set_disposition
        t_set_disposition.c
        ${SETDISPOSITION_EXTRACTED})
    target_include_directories(ntfs_set_disposition PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    target_compile_features(ntfs_set_disposition PRIVATE c_std_11)
    target_compile_options(ntfs_set_disposition PRIVATE -fshort-wchar -Wall -Wno-unused-function -g
        -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(ntfs_set_disposition PRIVATE -fsanitize=address,undefined)
    add_test(NAME ntfs_set_disposition COMMAND ntfs_set_disposition)
    set_tests_properties(ntfs_set_disposition PROPERTIES TIMEOUT 20)
endif()
