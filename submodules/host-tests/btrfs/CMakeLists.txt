# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Btrfs driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME btrfs.rename_delete SOURCE t_rename_delete.c COMPONENT btrfs)
host_c_test(NAME btrfs.damaged_item SOURCE t_damaged_item.c COMPONENT btrfs
    SOURCES ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/btrfs/checksum.c)
host_c_test(NAME btrfs.close_lock SOURCE t_close_lock.c COMPONENT btrfs)
host_c_test(NAME btrfs.dos_attrib SOURCE t_dos_attrib.c COMPONENT btrfs
    SOURCES ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/btrfs/checksum.c)
host_c_test(NAME btrfs.readonly_delete SOURCE t_readonly_delete.c COMPONENT btrfs)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/btrfs_verify_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/btrfs/volume.c
    FUNCTIONS BtrfsVerifyVolume)
host_c_test(NAME btrfs.verify_flag SOURCE t_verify_flag.c COMPONENT btrfs
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/btrfs_verify_code.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
