# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise Fast486 MMX PMADDWD boundary arithmetic and CMPXCHG8B write/fault paths
# COPYRIGHT:   Copyright 2026 LiberNT

set(FAST486_INCLUDES
    "${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/libs/fast486"
    "${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/fast486")

host_c_test(NAME fast486.pmaddwd SOURCE t_pmaddwd.c
    INCLUDES ${FAST486_INCLUDES}
    OPTIONS -fsanitize=undefined -fno-sanitize-recover=undefined
    LIBS -fsanitize=undefined)

host_c_test(NAME fast486.cmpxchg8b SOURCE t_cmpxchg8b.c
    INCLUDES ${FAST486_INCLUDES}
    OPTIONS -fsanitize=undefined -fno-sanitize-recover=undefined
    LIBS -fsanitize=undefined)
