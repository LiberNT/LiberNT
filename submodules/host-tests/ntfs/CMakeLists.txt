# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     NTFS cache coherence and paging write interleavings
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>

enable_language(CXX)

set(NTFSLIB_ROOT ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/fslib/ntfslib_new)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/volume_flush.h
    SOURCE ${NTFSLIB_ROOT}/env/km/km.cpp FUNCTIONS NtfsFlushVolumeContext)
add_executable(ntfs_volume_flush t_volume_flush.cpp ${CMAKE_CURRENT_BINARY_DIR}/volume_flush.h)
target_include_directories(ntfs_volume_flush PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${NTFSLIB_ROOT}/include/public)
target_compile_features(ntfs_volume_flush PRIVATE cxx_std_11)
target_compile_options(ntfs_volume_flush PRIVATE -fshort-wchar)
add_test(NAME ntfs.volume_flush COMMAND ntfs_volume_flush)

host_c_test(NAME ntfs.write_stamp SOURCE t_write_stamp.c COMPONENT ntfs)
host_c_test(NAME ntfs.basic_archive SOURCE t_basic_archive.c COMPONENT ntfs)
