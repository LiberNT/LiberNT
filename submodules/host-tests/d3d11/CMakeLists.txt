# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Direct3D 11 runtime host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

enable_language(CXX)

# The runtime uses the d3dukmdt.h of the SDK; Wine's copy of it stays out.
host_c_test(NAME d3d11.shader_signatures SOURCE t_shader_signatures.cpp COMPONENT d3d11
            DEFINES _WINSOCKAPI_ _WINSOCK2API_ _Thread_local=__thread stricmp=strcasecmp __WINE_D3DUKMDT_H)
host_c_test(NAME d3d11.output_source SOURCE t_output_source.cpp COMPONENT d3d11
            DEFINES _WINSOCKAPI_ _WINSOCK2API_ _Thread_local=__thread stricmp=strcasecmp __WINE_D3DUKMDT_H)
host_c_test(NAME d3d11.late_present SOURCE t_late_present.cpp COMPONENT d3d11
            DEFINES _WINSOCKAPI_ _WINSOCK2API_ _Thread_local=__thread stricmp=strcasecmp __WINE_D3DUKMDT_H)
host_c_test(NAME d3d11.exclusive_duplication SOURCE t_exclusive.c COMPONENT d3d11
            DEFINES _WINSOCKAPI_ _WINSOCK2API_ __WINE_D3DUKMDT_H LIBERNT_DXGI_D3DKMT_ADAPTER_ORDER)
host_c_test(NAME d3d11.scanout_release SOURCE t_scanout_release.c COMPONENT win32k
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk)
host_c_test(NAME d3d11.flip_display SOURCE t_flip_display.c COMPONENT d3d12
            DEFINES _WINSOCKAPI_ _WINSOCK2API_ __WINE_D3DUKMDT_H LIBERNT_DXGI_D3DKMT_ADAPTER_ORDER)
host_c_test(NAME d3d11.newest_frame SOURCE t_newest_frame.cpp COMPONENT d3d11
            DEFINES _WINSOCKAPI_ _WINSOCK2API_ _Thread_local=__thread stricmp=strcasecmp __WINE_D3DUKMDT_H)
host_c_test(NAME d3d11.nonblocking_present SOURCE t_nonblocking_present.cpp COMPONENT d3d11
            DEFINES _WINSOCKAPI_ _WINSOCK2API_ _Thread_local=__thread stricmp=strcasecmp __WINE_D3DUKMDT_H)
