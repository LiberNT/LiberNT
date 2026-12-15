# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build system host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

find_program(BUILDSYS_ARM_CLANG NAMES clang)
find_program(BUILDSYS_LLD_LINK NAMES lld-link lld-link-mp-21 lld-link-mp-19)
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
