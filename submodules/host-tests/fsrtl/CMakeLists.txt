# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     FsRtl name matcher host-test build configuration
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

host_c_test(NAME fsrtl_expression SOURCE t_fsrtlexpr.c COMPONENT ntoskrnl
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/modules/rostests/kmtests/include OPTIONS -O1 -fsanitize=address,undefined
    -fno-omit-frame-pointer LIBS -fsanitize=address,undefined TIMEOUT 20)
host_c_test(NAME fsrtl.notify_cancel_cleanup SOURCE t_notify_cancel_cleanup.c COMPONENT ntoskrnl
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/ntos/include LIBS pthread TIMEOUT 20)
host_c_test(NAME fsrtl.filter_no_pool SOURCE t_filter_no_pool.c COMPONENT ntoskrnl)
host_c_test(NAME fsrtl.ecp_lookaside SOURCE t_ecp_lookaside.c COMPONENT ntoskrnl)
