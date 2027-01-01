# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Audio compression manager tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME msacm32.pcm_formats SOURCE t_pcm_formats.c
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/msacm32 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_
            OPTIONS -ffunction-sections -fdata-sections -fsanitize=address,integer-divide-by-zero -fno-omit-frame-pointer
            LIBS -Wl,--gc-sections -fsanitize=address,integer-divide-by-zero)
