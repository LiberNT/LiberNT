# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
# PURPOSE:     UDF driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME udfs.verify_flag SOURCE t_verify_flag.c COMPONENT udfs
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/udfs/tag.c)
