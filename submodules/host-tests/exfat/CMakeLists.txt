# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     exFAT driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME exfat.overwrite_size SOURCE t_overwrite_size.c COMPONENT exfat)
host_c_test(NAME exfat.create_attribs SOURCE t_create_attribs.c COMPONENT exfat)
host_c_test(NAME exfat.close_lock SOURCE t_close_lock.c COMPONENT exfat)
host_c_test(NAME exfat.verify_flag SOURCE t_verify_flag.c COMPONENT exfat)

set(EXFAT_FATFS_DIR ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/fatfs)
add_executable(exfat_file_size t_file_size.c ${EXFAT_FATFS_DIR}/ffunicode.c)
target_include_directories(exfat_file_size PRIVATE ${EXFAT_FATFS_DIR})
target_compile_definitions(exfat_file_size PRIVATE __LIBERNT__)
target_compile_options(exfat_file_size PRIVATE -g -O1 -w)
add_test(NAME exfat.file_size COMMAND exfat_file_size)
set_tests_properties(exfat.file_size PROPERTIES TIMEOUT 20)
