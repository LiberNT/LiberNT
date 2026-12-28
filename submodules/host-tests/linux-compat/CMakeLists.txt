# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Linux kernel compatibility layer host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME linux_compat.alloc_pages_nowait SOURCE t_alloc_pages_nowait.c
            INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/drivers/linux-compat/include
            SOURCES ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/drivers/linux-compat/lc_mem.c)
