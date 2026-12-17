# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Audio device library tests
# COPYRIGHT:   Copyright 2026 LiberNT

foreach(Test device_watch endpoint_rank missing_wave_filter)
    host_c_test(NAME mmdevapi.${Test} SOURCE t_${Test}.c COMPONENT mmdevapi
        INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/mmdevapi DEFINES _WINSOCK2API_ _WINSOCKAPI_)
endforeach()
host_c_test(NAME mmdevapi.stored_endpoints SOURCE t_stored_endpoints.c COMPONENT mmdevapi
    SOURCES ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/mmdevapi/builder.c ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/mmdevapi/enumerator.c
    INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/mmdevapi DEFINES WIN32_LEAN_AND_MEAN _WINSOCK2API_ _WINSOCKAPI_)
