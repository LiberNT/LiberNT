# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     AVI file library tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME avifil32.wave_format SOURCE t_wave_format.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/avifil32 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
    DEFINES __WINESRC__ _WINSOCK2API_ _WINSOCKAPI_)
