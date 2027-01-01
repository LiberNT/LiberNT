# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     exFAT driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME exfat.overwrite_size SOURCE t_overwrite_size.c COMPONENT exfat)
host_c_test(NAME exfat.create_attribs SOURCE t_create_attribs.c COMPONENT exfat)
host_c_test(NAME exfat.close_lock SOURCE t_close_lock.c COMPONENT exfat)
host_c_test(NAME exfat.verify_flag SOURCE t_verify_flag.c COMPONENT exfat)

set(FATFS_DIR ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/fatfs)
host_c_test(NAME exfat.block_neighbours SOURCE t_block_neighbours.c COMPONENT exfat SOURCES ${FATFS_DIR}/ff.c ${FATFS_DIR}/ffunicode.c)
