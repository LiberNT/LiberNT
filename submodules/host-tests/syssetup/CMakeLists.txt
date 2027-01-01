# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     System setup tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(NetInst ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/netinst)
host_c_test(NAME syssetup.network_component SOURCE t_network_component.c COMPONENT syssetup INCLUDES ${NetInst}
            SOURCES ${NetInst}/netinst.c)
host_c_test(NAME syssetup.netcfg_component SOURCE t_netcfg_component.c
            DEFINES UNICODE _UNICODE _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/netcfgx ${NetInst}
            SOURCES ${NetInst}/netinst.c
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)

set(NetCfg ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/netcfgx)
set(NetCfgSources ${NetCfg}/configuration.c ${NetCfg}/componentlist.c ${NetCfg}/component.c ${NetCfg}/componentbindings.c
                  ${NetCfg}/componentenum.c ${NetCfg}/bindingpath.c ${NetCfg}/bindinginterface.c
                  ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/uuid/otherguids.c)
host_c_test(NAME syssetup.component_class SOURCE t_component_class.c
            DEFINES UNICODE _UNICODE _WINSOCK2API_ _WINSOCKAPI_ INCLUDES ${NetCfg}
            SOURCES ${NetCfg}/componentclass.c ${NetCfgSources}
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME syssetup.network_configuration SOURCE t_network_configuration.c
            DEFINES UNICODE _UNICODE _WINSOCK2API_ _WINSOCKAPI_ INCLUDES ${NetCfg}
            SOURCES ${NetCfgSources}
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
