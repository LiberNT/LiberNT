# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     DiskPart disk enumeration host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME diskpart.add_disk_without_scsi_address SOURCE t_add_disk_without_scsi_address.c COMPONENT diskpart)
