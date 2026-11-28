# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     ARM64 stack probe host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64|ARM64)$")
    return()
endif()

enable_language(ASM)
find_package(Threads REQUIRED)

add_executable(crt_chkstk_arm64 t_chkstk.c ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/crt/except/arm64/chkstk_asm.s)
target_compile_options(crt_chkstk_arm64 PRIVATE $<$<COMPILE_LANGUAGE:C>:-Wall -Wextra>)
target_link_libraries(crt_chkstk_arm64 PRIVATE Threads::Threads)
add_test(NAME crt.chkstk_arm64 COMMAND crt_chkstk_arm64)

add_executable(ke_chkstk_arm64 t_chkstk.c ${REACTOS_HOST_SOURCE_ROOT}/ntos/ke/arm64/chkstk.S)
target_compile_options(ke_chkstk_arm64 PRIVATE $<$<COMPILE_LANGUAGE:C>:-Wall -Wextra>)
target_link_libraries(ke_chkstk_arm64 PRIVATE Threads::Threads)
add_test(NAME ke.chkstk_arm64 COMMAND ke_chkstk_arm64)
