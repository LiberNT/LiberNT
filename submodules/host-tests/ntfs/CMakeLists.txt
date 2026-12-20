# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     NTFS cache coherence and paging write interleavings
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>

enable_language(CXX)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/cache_fill.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/fslib/ntfslib_new/env/km/km.cpp
    BLOCKS "#define NTFS_CACHE_BLOCK_SHIFT" "static ULONG NtfsCacheDirtyCount" "static ULONGLONG NtfsCacheWriteVersion" "static NTFS_PENDING_FILL"
    FUNCTIONS NtfsCacheNoteWrite NtfsCacheProbe NtfsCacheVictim NtfsCacheCopyOut NtfsCacheInstall NtfsCacheUpdateRange NtfsCacheDiscardOwner NtfsReadVolumeContext NtfsWriteVolumeContext)
add_executable(ntfs_cache_fill t_cache_fill.cpp ${CMAKE_CURRENT_BINARY_DIR}/cache_fill.h)
target_include_directories(ntfs_cache_fill PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ntfs.cache_fill COMMAND ntfs_cache_fill)

find_program(NTFS_TEST_CXX NAMES c++ clang++ g++)

host_c_test(NAME ntfs.write_stamp SOURCE t_write_stamp.c COMPONENT ntfs)
host_c_test(NAME ntfs.basic_archive SOURCE t_basic_archive.c COMPONENT ntfs)
