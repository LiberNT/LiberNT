# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     WLAN service profile host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/wlansvc_ssid_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/base/services/wlansvc/profile.c
    FUNCTIONS SsidFromText)
add_executable(wlansvc_ssid t_ssid.c ${CMAKE_CURRENT_BINARY_DIR}/wlansvc_ssid_code.h)
target_compile_options(wlansvc_ssid PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(wlansvc_ssid PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME wlansvc.ssid COMMAND wlansvc_ssid)
