# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     NTFS cache coherence and paging write interleavings
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>

find_program(NTFS_TEST_CXX NAMES c++ clang++ g++)

set(journal "${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/usn.c")
host_c_test(NAME ntfs.write_stamp SOURCE t_write_stamp.c COMPONENT ntfs SOURCES "${journal}")
host_c_test(NAME ntfs.basic_archive SOURCE t_basic_archive.c COMPONENT ntfs SOURCES "${journal}")

set(fixture "${CMAKE_CURRENT_BINARY_DIR}/settable.h")
host_extract("${fixture}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/modules/rostests/apitests/ntfs/SettableAttributes.c"
    BLOCKS "START_TEST(SettableAttributes)" "}")
add_executable(ntfs_settable_fixture t_settable_fixture.c "${fixture}")
target_include_directories(ntfs_settable_fixture PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME ntfs.settable_fixture COMMAND ntfs_settable_fixture)
