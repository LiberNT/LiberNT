# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Multimedia stream library tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME amstream.media_type SOURCE t_media_type.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/amstream ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)

host_c_test(NAME amstream.audio_times SOURCE t_audio_times.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/amstream ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)

host_c_test(NAME amstream.sample_format SOURCE t_sample_format.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/amstream ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)

host_c_test(NAME amstream.audio_format SOURCE t_audio_format.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/amstream ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)

host_c_test(NAME amstream.audio_status SOURCE t_audio_status.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/amstream ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
