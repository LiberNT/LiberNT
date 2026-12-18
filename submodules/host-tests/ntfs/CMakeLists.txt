# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     NTFS driver host-test build configuration
# COPYRIGHT:   Copyright 2026 LiberNT

find_program(NTFS_TEST_CXX NAMES c++ clang++ g++)

host_c_test(NAME ntfs.write_stamp SOURCE t_write_stamp.c COMPONENT ntfs)
host_c_test(NAME ntfs.basic_archive SOURCE t_basic_archive.c COMPONENT ntfs)

find_program(HOST_PYTHON3 NAMES python3 python)

# ntfs_device_control compiles NtfsFsdDeviceControl extracted verbatim from the
# production ntfsinit.c, so the test always exercises the current source.
if(HOST_PYTHON3)
    set(DEVCTL_EXTRACTED ${CMAKE_CURRENT_BINARY_DIR}/devctl_extracted.inc)
    add_custom_command(
        OUTPUT ${DEVCTL_EXTRACTED}
        COMMAND ${HOST_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/extract_devctl.py
                ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/ntfsinit.c
                ${DEVCTL_EXTRACTED}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/extract_devctl.py
                ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/ntfsinit.c
        COMMENT "Extracting NtfsFsdDeviceControl verbatim from ntfsinit.c")

    add_executable(ntfs_device_control
        t_device_control.c
        ${DEVCTL_EXTRACTED})
    target_include_directories(ntfs_device_control PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    target_compile_features(ntfs_device_control PRIVATE c_std_11)
    target_compile_options(ntfs_device_control PRIVATE -fshort-wchar -Wall -Wno-unused-function -g
        -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(ntfs_device_control PRIVATE -fsanitize=address,undefined)
    add_test(NAME ntfs_device_control COMMAND ntfs_device_control)
    set_tests_properties(ntfs_device_control PROPERTIES TIMEOUT 20)
endif()
