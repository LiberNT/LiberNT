# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Btrfs driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME btrfs.rename_delete SOURCE t_rename_delete.c COMPONENT btrfs)
host_c_test(NAME btrfs.damaged_item SOURCE t_damaged_item.c COMPONENT btrfs
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/btrfs/checksum.c)
host_c_test(NAME btrfs.close_lock SOURCE t_close_lock.c COMPONENT btrfs)
host_c_test(NAME btrfs.dos_attrib SOURCE t_dos_attrib.c COMPONENT btrfs
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/btrfs/checksum.c)
host_c_test(NAME btrfs.readonly_delete SOURCE t_readonly_delete.c COMPONENT btrfs)
host_c_test(NAME btrfs.verify_flag SOURCE t_verify_flag.c COMPONENT btrfs
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/btrfs/checksum.c)
host_c_test(NAME btrfs.set_times_race SOURCE t_set_times_race.c COMPONENT btrfs)
host_c_test(NAME btrfs.hard_link_data SOURCE t_hard_link_data.c COMPONENT btrfs)
host_c_test(NAME btrfs.cut_uncached SOURCE t_cut_uncached.c COMPONENT btrfs)
host_c_test(NAME btrfs.write_time SOURCE t_write_time.c COMPONENT btrfs)
host_c_test(NAME btrfs.directory_time SOURCE t_directory_time.c COMPONENT btrfs)
host_c_test(NAME btrfs.open_by_id SOURCE t_open_by_id.c COMPONENT btrfs)
