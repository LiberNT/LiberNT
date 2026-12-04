# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Broadcom H4 Bluetooth controller table host regression test
# COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>

add_executable(bcmh4bt_chip test.c ${REACTOS_HOST_SOURCE_ROOT}/drivers/bluetooth/bcmh4bt/bcmchip.c)
target_include_directories(bcmh4bt_chip PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${REACTOS_HOST_SOURCE_ROOT}/drivers/bluetooth/bcmh4bt)
target_compile_options(bcmh4bt_chip PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/shim.h -Wall -Wextra)
add_test(NAME bcmh4bt.chip COMMAND bcmh4bt_chip)
