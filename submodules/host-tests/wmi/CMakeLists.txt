# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     WMI host-test configuration
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME wmi.periodic_capture_lifetime SOURCE t_periodic_capture.c COMPONENT ntoskrnl
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/ntos/wmi)
host_c_test(NAME wmi.etw_control_level SOURCE t_etw_control_level.c COMPONENT ntoskrnl)
