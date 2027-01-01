# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
# PURPOSE:     CD-ROM class driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(CDROM ${LIBERNT_HOST_SOURCE_ROOT}/drivers/storage/class/cdrom)
host_c_test(NAME cdrom.device_count SOURCE t_device_count.c COMPONENT cdrom SOURCES ${CDROM}/guid.c)
host_c_test(NAME cdrom.verify_flag SOURCE t_verify_flag.c COMPONENT cdrom SOURCES ${CDROM}/guid.c)
