# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Disk image creator host-test build configuration
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

add_executable(mkdiskimg_tool ${REACTOS_HOST_SOURCE_ROOT}/sdk/tools/mkdiskimg/mkdiskimg.c)
target_compile_options(mkdiskimg_tool PRIVATE -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(mkdiskimg_tool PRIVATE -fsanitize=address,undefined)

add_executable(mkdiskimg_hybrid_cd t_hybridcd.c)
target_compile_features(mkdiskimg_hybrid_cd PRIVATE c_std_11)
target_compile_options(mkdiskimg_hybrid_cd PRIVATE -Wall -Werror -g -O1)
add_test(NAME mkdiskimg.hybrid_cd
         COMMAND mkdiskimg_hybrid_cd $<TARGET_FILE:mkdiskimg_tool> ${CMAKE_CURRENT_BINARY_DIR})
set_tests_properties(mkdiskimg.hybrid_cd PROPERTIES TIMEOUT 20)

find_package(Python3 QUIET COMPONENTS Interpreter)
find_program(MKDISKIMG_X86_CLANG NAMES clang)
find_program(MKDISKIMG_X86_LD NAMES ld.lld)
find_program(MKDISKIMG_X86_QEMU NAMES qemu-system-x86_64)
if(Python3_Interpreter_FOUND AND MKDISKIMG_X86_CLANG AND MKDISKIMG_X86_LD AND MKDISKIMG_X86_QEMU)
    add_test(NAME mkdiskimg.hybrid_cd_bios_boot
             COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/hybrid-cd-bios-boot-test.py
                 --root ${REACTOS_HOST_SOURCE_ROOT} --mkdiskimg $<TARGET_FILE:mkdiskimg_tool>
                 --clang ${MKDISKIMG_X86_CLANG} --ld ${MKDISKIMG_X86_LD} --qemu ${MKDISKIMG_X86_QEMU})
    set_tests_properties(mkdiskimg.hybrid_cd_bios_boot PROPERTIES TIMEOUT 90)
    if(HOST_TEST_FATTEN AND HOST_TEST_NTFSWIM AND NOT CMAKE_HOST_WIN32)
        add_test(NAME mkdiskimg.disk_bios_boot
                 COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/disk-bios-boot-test.py
                     --root ${REACTOS_HOST_SOURCE_ROOT} --mkdiskimg $<TARGET_FILE:mkdiskimg_tool>
                     --fatten $<TARGET_FILE:fatten_tool> --ntfsimg $<TARGET_FILE:ntfswim_ntfsimg>
                     --clang ${MKDISKIMG_X86_CLANG} --ld ${MKDISKIMG_X86_LD} --qemu ${MKDISKIMG_X86_QEMU})
        set_tests_properties(mkdiskimg.disk_bios_boot PROPERTIES TIMEOUT 120)
    endif()
endif()
