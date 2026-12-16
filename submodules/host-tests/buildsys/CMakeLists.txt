# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build system host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

find_program(BUILDSYS_ARM_CLANG NAMES clang)
find_program(BUILDSYS_LLD_LINK NAMES lld-link lld-link-mp-21 lld-link-mp-19)
if(BUILDSYS_ARM_CLANG)
    set(POOL_NEON_DIR ${CMAKE_CURRENT_BINARY_DIR}/arm-pool-neon)
    add_custom_command(OUTPUT ${POOL_NEON_DIR}/options.rsp ${POOL_NEON_DIR}/wiring.txt
        COMMAND ${CMAKE_COMMAND} -DMACROS=${REACTOS_HOST_SOURCE_ROOT}/sdk/cmake/CMakeMacros.cmake
                -DBOOTLOADER=${REACTOS_HOST_SOURCE_ROOT}/bootloader/CMakeLists.txt -DOUTPUT=${POOL_NEON_DIR}/options.rsp
                -DWIRING=${POOL_NEON_DIR}/wiring.txt -P ${CMAKE_CURRENT_SOURCE_DIR}/arm_pool_neon_options.cmake
        DEPENDS ${REACTOS_HOST_SOURCE_ROOT}/sdk/cmake/CMakeMacros.cmake ${REACTOS_HOST_SOURCE_ROOT}/bootloader/CMakeLists.txt
                ${CMAKE_CURRENT_SOURCE_DIR}/arm_pool_neon_options.cmake
        VERBATIM)
    set(POOL_NEON_CFLAGS --target=arm-w64-mingw32 -march=armv7-a -mthumb -O2 -S)
    add_custom_command(OUTPUT ${POOL_NEON_DIR}/plain.s
        COMMAND ${BUILDSYS_ARM_CLANG} ${POOL_NEON_CFLAGS} ${CMAKE_CURRENT_SOURCE_DIR}/arm_pool_neon_probe.c -o ${POOL_NEON_DIR}/plain.s
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/arm_pool_neon_probe.c
        VERBATIM)
    add_custom_command(OUTPUT ${POOL_NEON_DIR}/pool.s
        COMMAND ${BUILDSYS_ARM_CLANG} ${POOL_NEON_CFLAGS} @${POOL_NEON_DIR}/options.rsp
                ${CMAKE_CURRENT_SOURCE_DIR}/arm_pool_neon_probe.c -o ${POOL_NEON_DIR}/pool.s
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/arm_pool_neon_probe.c ${POOL_NEON_DIR}/options.rsp
        VERBATIM)
    add_custom_target(buildsys_arm_pool_neon_probe ALL DEPENDS ${POOL_NEON_DIR}/wiring.txt ${POOL_NEON_DIR}/plain.s ${POOL_NEON_DIR}/pool.s)
    add_executable(buildsys_arm_pool_neon_align t_arm_pool_neon_align.c)
    target_include_directories(buildsys_arm_pool_neon_align PRIVATE ${HOSTWDK_DIR}/include)
    add_test(NAME buildsys.arm_pool_neon_align COMMAND buildsys_arm_pool_neon_align ${POOL_NEON_DIR}/wiring.txt
        ${POOL_NEON_DIR}/plain.s ${POOL_NEON_DIR}/pool.s)
endif()
if(BUILDSYS_ARM_CLANG AND BUILDSYS_LLD_LINK)
    set(KBDLAYOUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/kbdlayout-arm)
    add_custom_command(OUTPUT ${KBDLAYOUT_DIR}/options.rsp
        COMMAND ${CMAKE_COMMAND} -DSOURCE=${REACTOS_HOST_SOURCE_ROOT}/dll/keyboard/CMakeLists.txt
                -DOUTPUT=${KBDLAYOUT_DIR}/options.rsp -P ${CMAKE_CURRENT_SOURCE_DIR}/kbdlayout_options.cmake
        DEPENDS ${REACTOS_HOST_SOURCE_ROOT}/dll/keyboard/CMakeLists.txt ${CMAKE_CURRENT_SOURCE_DIR}/kbdlayout_options.cmake
        VERBATIM)
    add_custom_command(OUTPUT ${KBDLAYOUT_DIR}/kbdtest.o
        COMMAND ${BUILDSYS_ARM_CLANG} --target=arm-w64-mingw32 -mthumb -O1
                -c ${CMAKE_CURRENT_SOURCE_DIR}/kbdlayout_arm_probe.c -o ${KBDLAYOUT_DIR}/kbdtest.o
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/kbdlayout_arm_probe.c
        VERBATIM)
    add_custom_command(OUTPUT ${KBDLAYOUT_DIR}/kbdtest.dll
        COMMAND ${BUILDSYS_LLD_LINK} /dll /noentry /machine:arm /base:0x5FFF0000 /subsystem:native
                /def:${CMAKE_CURRENT_SOURCE_DIR}/kbdlayout_arm_probe.def /out:${KBDLAYOUT_DIR}/kbdtest.dll
                @${KBDLAYOUT_DIR}/options.rsp ${KBDLAYOUT_DIR}/kbdtest.o
        DEPENDS ${KBDLAYOUT_DIR}/options.rsp ${KBDLAYOUT_DIR}/kbdtest.o ${CMAKE_CURRENT_SOURCE_DIR}/kbdlayout_arm_probe.def
        VERBATIM)
    add_custom_target(buildsys_kbdlayout_arm_probe ALL DEPENDS ${KBDLAYOUT_DIR}/kbdtest.dll)
    add_executable(buildsys_kbdlayout_arm_thumb_bit t_kbdlayout_arm_thumb_bit.c)
    target_include_directories(buildsys_kbdlayout_arm_thumb_bit PRIVATE ${HOSTWDK_DIR}/include)
    add_test(NAME buildsys.kbdlayout_arm_thumb_bit COMMAND buildsys_kbdlayout_arm_thumb_bit ${KBDLAYOUT_DIR}/kbdtest.dll)
endif()
