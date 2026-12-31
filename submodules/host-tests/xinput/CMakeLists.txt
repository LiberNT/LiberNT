# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     XInput host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(HIDPARSER ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/drivers/hidparser)
host_c_test(NAME xinput.bluetooth_pad SOURCE t_bluetooth_pad.c DEFINES __WINESRC__ DECLSPEC_HOTPATCH= wcsicmp=_wcsicmp
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/xinput1_3/hidpad.c ${HIDPARSER}/hidp.c ${HIDPARSER}/parser.c)
host_c_test(NAME xinput.mark_device_id SOURCE t_mark_device_id.c)

set(DINPUT ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/dinput)
host_c_test(NAME xinput.gaming_input_pad SOURCE t_gaming_input_pad.c
    INCLUDES ${DINPUT} ${LIBERNT_BINARY_DIR}/dll/win32/windows.gaming.input
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/windows.gaming.input
    DEFINES __WINESRC__ _USE_MATH_DEFINES wcsicmp=_wcsicmp wcsnicmp=_wcsnicmp swprintf=_snwprintf
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/xinput1_3/hidpad.c ${HIDPARSER}/hidp.c ${HIDPARSER}/parser.c)
host_c_test(NAME xinput.collection_name SOURCE t_collection_name.c)
