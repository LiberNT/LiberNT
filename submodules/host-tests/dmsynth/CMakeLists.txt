# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     DirectMusic synthesizer tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME dmsynth.wave_download SOURCE t_wave_download.c DEFINES __WINESRC__ _WINSOCK2API_ _WINSOCKAPI_ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/dmsynth ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/dmusic
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/fluidsynth/include
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine ${LIBERNT_BINARY_DIR}/sdk/include/wine
            OPTIONS -ffunction-sections -fdata-sections LIBS -Wl,--gc-sections m)
