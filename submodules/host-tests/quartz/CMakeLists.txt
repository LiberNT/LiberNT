# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     DirectShow filter tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME quartz.mpeg_audio SOURCE t_mpeg_audio.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS MPG123_NO_LARGENAME _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/quartz ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/libs/libmpg123
            OPTIONS -fsanitize=address -fno-omit-frame-pointer -Wno-incompatible-pointer-types LIBS -fsanitize=address)
