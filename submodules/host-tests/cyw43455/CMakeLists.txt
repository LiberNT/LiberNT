# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     CYW43455 Native 802.11 miniport host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/cyw43455_reset_oid.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/cyw43455/oid.c
    FUNCTIONS CywIndicateDisassociation CywOidResetRequest? CywMiniportOidRequest)
add_executable(cyw43455_reset t_reset.c ${CMAKE_CURRENT_BINARY_DIR}/cyw43455_reset_oid.h)
target_compile_options(cyw43455_reset PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(cyw43455_reset PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME cyw43455.reset COMMAND cyw43455_reset)
