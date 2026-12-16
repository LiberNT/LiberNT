# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     CRT host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

add_executable(crt_fltround t_fltround.c)
target_include_directories(crt_fltround PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/crt/math)
target_compile_options(crt_fltround PRIVATE -fno-builtin -Wall -Wextra)
target_link_libraries(crt_fltround PRIVATE m)
add_test(NAME crt.fltround COMMAND crt_fltround)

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

find_package(Python3 QUIET COMPONENTS Interpreter)
find_program(CRT_OBJDUMP NAMES llvm-objdump objdump)
if(Python3_Interpreter_FOUND AND CRT_OBJDUMP)
    add_test(NAME crt.lse_atomics COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/lse-atomics-test.py
        --source ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/vcruntime/arm64/lse.S --cc ${CMAKE_C_COMPILER} --objdump ${CRT_OBJDUMP})
    add_test(NAME crt.a53_erratum_835769 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/a53-erratum-835769-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER} --objdump ${CRT_OBJDUMP})
    add_test(NAME crt.arm64_register_access COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/arm64-register-access-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME crt.a53_erratum_843419 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/a53-erratum-843419-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
endif()
