# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Realtek RTL8188EU CCMP and TKIP framing host tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/rtl8188eu_crypto_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/rtl8188eu/rtl8188eu_usb.c
    FUNCTIONS Rtl8InsertTxCryptoHeader Rtl8StripRxCrypto)
add_executable(rtl8188eu_crypto t_crypto.c ${CMAKE_CURRENT_BINARY_DIR}/rtl8188eu_crypto_code.h)
target_compile_options(rtl8188eu_crypto PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(rtl8188eu_crypto PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME rtl8188eu.crypto COMMAND rtl8188eu_crypto)
