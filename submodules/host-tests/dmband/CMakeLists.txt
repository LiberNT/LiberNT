# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     DirectMusic band tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME dmband.band_list SOURCE t_band_list.c DEFINES __WINESRC__ _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/dmband ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/dmusic
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine ${LIBERNT_BINARY_DIR}/sdk/include/wine
            OPTIONS -ftrivial-auto-var-init=pattern)
