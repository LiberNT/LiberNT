# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build system host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

find_program(BUILDSYS_ARM_CLANG NAMES clang)
find_program(BUILDSYS_LLD_LINK NAMES lld-link lld-link-mp-21 lld-link-mp-19)
if(BUILDSYS_ARM_CLANG)
    set(POOL_NEON_DIR ${CMAKE_CURRENT_BINARY_DIR}/arm-pool-neon)
    add_custom_command(OUTPUT ${POOL_NEON_DIR}/options.rsp ${POOL_NEON_DIR}/wiring.txt
        COMMAND ${CMAKE_COMMAND} -DMACROS=${LIBERNT_HOST_SOURCE_ROOT}/sdk/cmake/CMakeMacros.cmake
                -DBOOTLOADER=${LIBERNT_HOST_SOURCE_ROOT}/bootloader/CMakeLists.txt -DOUTPUT=${POOL_NEON_DIR}/options.rsp
                -DWIRING=${POOL_NEON_DIR}/wiring.txt -P ${CMAKE_CURRENT_SOURCE_DIR}/arm_pool_neon_options.cmake
        DEPENDS ${LIBERNT_HOST_SOURCE_ROOT}/sdk/cmake/CMakeMacros.cmake ${LIBERNT_HOST_SOURCE_ROOT}/bootloader/CMakeLists.txt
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
        COMMAND ${CMAKE_COMMAND} -DSOURCE=${LIBERNT_HOST_SOURCE_ROOT}/dll/keyboard/CMakeLists.txt
                -DOUTPUT=${KBDLAYOUT_DIR}/options.rsp -P ${CMAKE_CURRENT_SOURCE_DIR}/kbdlayout_options.cmake
        DEPENDS ${LIBERNT_HOST_SOURCE_ROOT}/dll/keyboard/CMakeLists.txt ${CMAKE_CURRENT_SOURCE_DIR}/kbdlayout_options.cmake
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

find_program(BUILDSYS_LD NAMES ld.lld ld.lld-mp-21 ld.lld-mp-19)
find_program(BUILDSYS_ARM_QEMU NAMES qemu-system-arm)
if(BUILDSYS_ARM_CLANG AND BUILDSYS_LD AND BUILDSYS_ARM_QEMU)
    set(STACK_PROBE_DIR ${CMAKE_CURRENT_BINARY_DIR}/arm-stack-probe)
    set(STACK_PROBE_TARGET --target=armv7a-none-eabi -mfloat-abi=softfp -march=armv7-a -mfpu=vfpv3)
    add_custom_command(OUTPUT ${STACK_PROBE_DIR}/image.elf
        COMMAND ${BUILDSYS_ARM_CLANG} ${STACK_PROBE_TARGET} -x assembler-with-cpp
                -c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/crt/except/arm/chkstk_asm.s -o ${STACK_PROBE_DIR}/probe.o
        COMMAND ${BUILDSYS_ARM_CLANG} ${STACK_PROBE_TARGET} -c ${CMAKE_CURRENT_SOURCE_DIR}/arm_stack_probe_harness.S
                -o ${STACK_PROBE_DIR}/harness_asm.o
        COMMAND ${BUILDSYS_ARM_CLANG} ${STACK_PROBE_TARGET} -O1 -mthumb -ffreestanding -fno-builtin
                -c ${CMAKE_CURRENT_SOURCE_DIR}/arm_stack_probe_harness.c -o ${STACK_PROBE_DIR}/harness.o
        COMMAND ${BUILDSYS_LD} -T ${CMAKE_CURRENT_SOURCE_DIR}/../ke/arm_harness.ld -o ${STACK_PROBE_DIR}/image.elf
                ${STACK_PROBE_DIR}/probe.o ${STACK_PROBE_DIR}/harness_asm.o ${STACK_PROBE_DIR}/harness.o
        DEPENDS ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/crt/except/arm/chkstk_asm.s
                ${CMAKE_CURRENT_SOURCE_DIR}/arm_stack_probe_harness.S ${CMAKE_CURRENT_SOURCE_DIR}/arm_stack_probe_harness.c
                ${CMAKE_CURRENT_SOURCE_DIR}/../ke/arm_harness.ld
        VERBATIM)
    add_custom_target(buildsys_arm_stack_probe_image ALL DEPENDS ${STACK_PROBE_DIR}/image.elf)
    add_test(NAME buildsys.arm_stack_probe
        COMMAND ${CMAKE_COMMAND} -DCLANG_CMAKE=${LIBERNT_HOST_SOURCE_ROOT}/sdk/cmake/clang.cmake -DWORK=${STACK_PROBE_DIR}
                -DQEMU=${BUILDSYS_ARM_QEMU} -DIMAGE=${STACK_PROBE_DIR}/image.elf -P ${CMAKE_CURRENT_SOURCE_DIR}/arm_stack_probe.cmake)
    set_tests_properties(buildsys.arm_stack_probe PROPERTIES TIMEOUT 60)
endif()

find_program(BUILDSYS_NINJA NAMES ninja ninja-build)
find_program(BUILDSYS_LLVM_AR NAMES llvm-ar llvm-ar-21 llvm-ar-20 llvm-ar-19)
if(BUILDSYS_NINJA AND BUILDSYS_LLVM_AR)
    add_test(NAME buildsys.export_sdk_libraries
        COMMAND ${CMAKE_COMMAND} -DMACROS=${LIBERNT_HOST_SOURCE_ROOT}/sdk/cmake/CMakeMacros.cmake
                -DNINJA=${BUILDSYS_NINJA} -DARCHIVER=${BUILDSYS_LLVM_AR}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/export_sdk_libraries.cmake)
endif()

if(BUILDSYS_NINJA AND NOT CMAKE_HOST_WIN32)
    add_test(NAME buildsys.idl_header_dependency
        COMMAND ${CMAKE_COMMAND} -DSUPPORT=${LIBERNT_HOST_SOURCE_ROOT}/sdk/cmake/widl-support.cmake
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/idl-header-dependency -DNINJA=${BUILDSYS_NINJA}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/idl_header_dependency.cmake)
    set_tests_properties(buildsys.idl_header_dependency PROPERTIES TIMEOUT 60)
endif()

find_package(Git QUIET)
if(GIT_FOUND)
    add_test(NAME buildsys.version_from_tag
        COMMAND ${CMAKE_COMMAND} -DWORK=${CMAKE_CURRENT_BINARY_DIR}/version-from-tag
                -P ${CMAKE_CURRENT_SOURCE_DIR}/version_from_tag.cmake
        WORKING_DIRECTORY ${LIBERNT_HOST_SOURCE_ROOT})
endif()

add_test(NAME buildsys.utf8_manifest_read
    COMMAND ${CMAKE_COMMAND}
            -DPACK_SCRIPT=${LIBERNT_HOST_SOURCE_ROOT}/sdk/cmake/pack_rosprofiler_symbols.cmake
            -DFORMAT_SCRIPT=${LIBERNT_HOST_SOURCE_ROOT}/sdk/cmake/format_ram_partition.cmake
            -DCC=${CMAKE_C_COMPILER}
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/utf8-manifest-read
            -P ${CMAKE_CURRENT_SOURCE_DIR}/utf8_manifest_read.cmake)
