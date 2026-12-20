# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     NTFS cache coherence and paging write interleavings
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>

host_extract(${CMAKE_CURRENT_BINARY_DIR}/shutdown.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/ntfsinit.c FUNCTIONS NtfsShutdownVolume? NtfsShutdownVolumes? NtfsFsdShutdown)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/shutdown_pnp.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/pnp.c FUNCTIONS NtfsMarkVolumeRemoved)
add_executable(ntfs_shutdown t_shutdown.c ${CMAKE_CURRENT_BINARY_DIR}/shutdown.h ${CMAKE_CURRENT_BINARY_DIR}/shutdown_pnp.h)
target_include_directories(ntfs_shutdown PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ntfs.shutdown COMMAND ntfs_shutdown)

find_program(NTFS_TEST_CXX NAMES c++ clang++ g++)

host_c_test(NAME ntfs.write_stamp SOURCE t_write_stamp.c COMPONENT ntfs)
host_c_test(NAME ntfs.basic_archive SOURCE t_basic_archive.c COMPONENT ntfs)
