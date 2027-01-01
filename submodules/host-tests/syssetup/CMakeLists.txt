# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     System setup tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(NetInst ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/netinst)
host_c_test(NAME syssetup.network_component SOURCE t_network_component.c COMPONENT syssetup INCLUDES ${NetInst}
            SOURCES ${NetInst}/netinst.c)
