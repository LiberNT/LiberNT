# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     XInput host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(HIDPARSER ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/drivers/hidparser)
host_c_test(NAME xinput.bluetooth_pad SOURCE t_bluetooth_pad.c DEFINES __WINESRC__ DECLSPEC_HOTPATCH= wcsicmp=_wcsicmp
    SOURCES ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/xinput1_3/hidpad.c ${HIDPARSER}/hidp.c ${HIDPARSER}/parser.c)
host_c_test(NAME xinput.mark_device_id SOURCE t_mark_device_id.c)

set(DINPUT ${REACTOS_HOST_SOURCE_ROOT}/dll/directx/wine/dinput)
host_extract("${CMAKE_CURRENT_BINARY_DIR}/dinput_objects.h" SOURCE ${DINPUT}/joystick_hid.c
    FUNCTIONS object_usage_to_guid enum_object check_pid_effect_axis_caps aspect_from_units set_axis_type enum_objects)
host_extract("${CMAKE_CURRENT_BINARY_DIR}/dinput_match.h" SOURCE ${DINPUT}/device.c
    FUNCTIONS match_device_object dinput_device_init_user_format)
host_c_test(NAME xinput.gaming_input_pad SOURCE t_gaming_input_pad.c
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${DINPUT} ${REACTOS_BINARY_DIR}/dll/win32/windows.gaming.input
        ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/windows.gaming.input
    DEFINES __WINESRC__ _USE_MATH_DEFINES wcsicmp=_wcsicmp wcsnicmp=_wcsnicmp swprintf=_snwprintf
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/dinput_objects.h ${CMAKE_CURRENT_BINARY_DIR}/dinput_match.h
        ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/xinput1_3/hidpad.c ${HIDPARSER}/hidp.c ${HIDPARSER}/parser.c)
host_c_test(NAME xinput.collection_name SOURCE t_collection_name.c)
