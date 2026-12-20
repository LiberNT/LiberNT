# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     NTFS cache coherence and paging write interleavings
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>

find_program(NTFS_TEST_CXX NAMES c++ clang++ g++)

host_c_test(NAME ntfs.write_stamp SOURCE t_write_stamp.c COMPONENT ntfs)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/removal.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/pnp.c FUNCTIONS NtfsUnlockVolumeForPnp NtfsLockVolumeForPnp)
add_executable(ntfs_removal t_removal.c ${CMAKE_CURRENT_BINARY_DIR}/removal.h)
target_include_directories(ntfs_removal PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ntfs.removal COMMAND ntfs_removal)

host_c_test(NAME ntfs.basic_archive SOURCE t_basic_archive.c COMPONENT ntfs)
