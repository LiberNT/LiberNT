# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     DirectShow filter tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME quartz.mpeg_audio SOURCE t_mpeg_audio.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS MPG123_NO_LARGENAME _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/quartz ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/libs/libmpg123
            OPTIONS -fsanitize=address -fno-omit-frame-pointer -Wno-incompatible-pointer-types LIBS -fsanitize=address)

set(StrmbaseDir ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/strmbase)
host_c_test(NAME quartz.sound_format SOURCE t_sound_format.c SOURCES guids.c ${StrmbaseDir}/filter.c ${StrmbaseDir}/pin.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/quartz ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -fsanitize=address -fsanitize-recover=address -fno-omit-frame-pointer LIBS -fsanitize=address)

host_c_test(NAME quartz.video_format SOURCE t_video_format.c SOURCES guids.c ${StrmbaseDir}/filter.c ${StrmbaseDir}/pin.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/quartz ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -fsanitize=address -fsanitize-recover=address -fno-omit-frame-pointer LIBS -fsanitize=address)

host_c_test(NAME quartz.parser_format SOURCE t_parser_format.c SOURCES guids.c parser_guids.c ${StrmbaseDir}/filter.c ${StrmbaseDir}/pin.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/winegstreamer ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/winegstreamer/reactos
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -fsanitize=address -fsanitize-recover=address -fno-omit-frame-pointer LIBS -fsanitize=address)
