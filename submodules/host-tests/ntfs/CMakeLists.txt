# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     NTFS driver host-test build configuration
# COPYRIGHT:   Copyright 2026 LiberNT

find_program(HOST_PYTHON3 NAMES python3 python)

# ntfs_cleanup_iostatus compiles NtfsFsdCleanup extracted verbatim from the
# production ntfsinit.c, so the test always exercises the current source.
if(HOST_PYTHON3)
    set(CLEANUP_EXTRACTED ${CMAKE_CURRENT_BINARY_DIR}/cleanup_extracted.inc)
    add_custom_command(
        OUTPUT ${CLEANUP_EXTRACTED}
        COMMAND ${HOST_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/extract_cleanup.py
                ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/ntfsinit.c
                ${CLEANUP_EXTRACTED}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/extract_cleanup.py
                ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/ntfsinit.c
        COMMENT "Extracting NtfsFsdCleanup verbatim from ntfsinit.c")

    add_executable(ntfs_cleanup_iostatus
        t_cleanup_iostatus.c
        ${CLEANUP_EXTRACTED})
    target_include_directories(ntfs_cleanup_iostatus PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    target_compile_features(ntfs_cleanup_iostatus PRIVATE c_std_11)
    target_compile_options(ntfs_cleanup_iostatus PRIVATE -fshort-wchar -Wall -Wno-unused-function -g
        -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(ntfs_cleanup_iostatus PRIVATE -fsanitize=address,undefined)
    add_test(NAME ntfs_cleanup_iostatus COMMAND ntfs_cleanup_iostatus)
    set_tests_properties(ntfs_cleanup_iostatus PROPERTIES TIMEOUT 20)
endif()
