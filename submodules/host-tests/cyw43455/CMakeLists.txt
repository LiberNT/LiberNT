# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     CYW43xx SDIO firmware and board NVRAM selection host regression test
# COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>

add_executable(cyw43455_fwselect test.c ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/cyw43455/fwselect.c)
target_include_directories(cyw43455_fwselect PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/cyw43455)
target_compile_options(cyw43455_fwselect PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/shim.h -Wall -Wextra)
add_test(NAME cyw43455.fwselect COMMAND cyw43455_fwselect)
