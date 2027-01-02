# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build system host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

find_program(BUILDSYS_ARM_CLANG NAMES clang)
find_program(BUILDSYS_LD NAMES ld.lld ld.lld-mp-21 ld.lld-mp-19)
find_program(BUILDSYS_NINJA NAMES ninja ninja-build)
if(BUILDSYS_ARM_CLANG AND BUILDSYS_LD AND BUILDSYS_NINJA)
    set(OPTIONS_DIR ${CMAKE_CURRENT_BINARY_DIR}/options)
    set(OPTIONS_CONFIGURE ${CMAKE_COMMAND} -S ${CMAKE_CURRENT_SOURCE_DIR}/options -G Ninja -DCMAKE_MAKE_PROGRAM=${BUILDSYS_NINJA}
        -DLIBERNT_SOURCE_DIR=${LIBERNT_HOST_SOURCE_ROOT} -DLINKER=${BUILDSYS_LD} -DCMAKE_C_COMPILER=${BUILDSYS_ARM_CLANG})
    set(OPTIONS_OBJECTS CMakeFiles/plain.dir/pool.c.obj CMakeFiles/kernel.dir/pool.c.obj CMakeFiles/efi.dir/pool.c.obj)
    list(TRANSFORM OPTIONS_OBJECTS PREPEND ${OPTIONS_DIR}/arm/ OUTPUT_VARIABLE OPTIONS_LISTINGS)
    add_custom_command(OUTPUT ${OPTIONS_LISTINGS} ${OPTIONS_DIR}/arm/kbdtest.dll
        COMMAND ${OPTIONS_CONFIGURE} -B ${OPTIONS_DIR}/arm -DARCH=arm -DCMAKE_C_COMPILER_TARGET=arm-w64-mingw32
        COMMAND ${BUILDSYS_NINJA} -C ${OPTIONS_DIR}/arm ${OPTIONS_OBJECTS} kbdtest.dll
        DEPENDS ${LIBERNT_HOST_SOURCE_ROOT}/sdk/cmake/clang.cmake ${LIBERNT_HOST_SOURCE_ROOT}/sdk/cmake/CMakeMacros.cmake
                ${LIBERNT_HOST_SOURCE_ROOT}/bootloader/CMakeLists.txt ${LIBERNT_HOST_SOURCE_ROOT}/dll/keyboard/CMakeLists.txt
                options/CMakeLists.txt arm_pool_neon_probe.c kbdlayout_arm_probe.c kbdlayout_arm_probe.def
        VERBATIM)
    add_custom_target(buildsys_options ALL DEPENDS ${OPTIONS_LISTINGS} ${OPTIONS_DIR}/arm/kbdtest.dll)
    foreach(Test arm_pool_neon_align kbdlayout_arm_thumb_bit)
        add_executable(buildsys_${Test} t_${Test}.c)
        target_include_directories(buildsys_${Test} PRIVATE ${HOSTWDK_DIR}/include)
        add_dependencies(buildsys_${Test} buildsys_options)
    endforeach()
    add_test(NAME buildsys.arm_pool_neon_align COMMAND buildsys_arm_pool_neon_align ${OPTIONS_LISTINGS})
    add_test(NAME buildsys.kbdlayout_arm_thumb_bit COMMAND buildsys_kbdlayout_arm_thumb_bit ${OPTIONS_DIR}/arm/kbdtest.dll)
endif()

find_program(BUILDSYS_ARM_QEMU NAMES qemu-system-arm)
if(BUILDSYS_ARM_CLANG AND BUILDSYS_LD AND BUILDSYS_NINJA AND BUILDSYS_ARM_QEMU)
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
        COMMAND ${CMAKE_COMMAND} "-DCONFIGURE=${OPTIONS_CONFIGURE}" -DWORK=${STACK_PROBE_DIR}
                -DQEMU=${BUILDSYS_ARM_QEMU} -DIMAGE=${STACK_PROBE_DIR}/image.elf -P ${CMAKE_CURRENT_SOURCE_DIR}/arm_stack_probe.cmake)
    set_tests_properties(buildsys.arm_stack_probe PROPERTIES TIMEOUT 60)
endif()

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
