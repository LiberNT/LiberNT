# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     AVI file library tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME avifil32.wave_format SOURCE t_wave_format.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/avifil32 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
    DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_)

host_c_test(NAME avifil32.stream_time SOURCE t_stream_time.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/avifil32 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
    DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_
    OPTIONS -ffunction-sections -fdata-sections LIBS -Wl,--gc-sections)

host_c_test(NAME avifil32.avi_headers SOURCE t_avi_headers.c
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/avifil32/extrachunk.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/avifil32 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
    DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_ _msize=malloc_usable_size
    OPTIONS -ffunction-sections -fdata-sections -fsanitize=address -fno-omit-frame-pointer
    LIBS -Wl,--gc-sections -fsanitize=address)

host_c_test(NAME avifil32.acm_stream SOURCE t_acm_stream.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/avifil32 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
    DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_
    OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)

host_c_test(NAME avifil32.wave_write SOURCE t_wave_write.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/avifil32 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
    DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_)

host_c_test(NAME avifil32.palette_changes SOURCE t_palette_changes.c
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/avifil32/api.c ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/avifil32/avifile.c
            ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/avifil32/editstream.c ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/avifil32/extrachunk.c
            ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/avifil32/getframe.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/avifil32 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
    DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_ _msize=malloc_usable_size
    OPTIONS -ffunction-sections -fdata-sections -fsanitize=address -fno-omit-frame-pointer
    LIBS -Wl,--gc-sections -fsanitize=address)
