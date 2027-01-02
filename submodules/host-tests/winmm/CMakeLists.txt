# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     winmm's wave device map on a default device change (dll/win32/winmm/devmap.h, the code winmm.dll compiles), under ASan and UBSan
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

host_c_test(NAME winmm.devmap SOURCE t_devmap.c OPTIONS -O1 -fsanitize=address,undefined -fno-omit-frame-pointer
    LIBS -fsanitize=address,undefined TIMEOUT 20)

host_c_test(NAME winmm.sound_format SOURCE t_sound_format.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/winmm ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -ffunction-sections -fdata-sections LIBS -Wl,--gc-sections)
host_c_test(NAME winmm.joystick_devices SOURCE t_joystick_devices.c
            DEFINES __WINESRC__ _WINSOCK2API_ _WINSOCKAPI_ DECLSPEC_HOTPATCH=
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/winmm ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -ffunction-sections -fdata-sections LIBS -Wl,--gc-sections)