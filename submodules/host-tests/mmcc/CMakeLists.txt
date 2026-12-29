# PROJECT:     ReactOS host-native tests
# FILE:        submodules/host-tests/mmcc/CMakeLists.txt
# PURPOSE:     Memory and cache manager host-test configuration
#
# SPDX-FileCopyrightText: 2026 Ahmed ARIF
# SPDX-License-Identifier: GPL-3.0-only

set(MMCC_KERNEL_ROOT "${REACTOS_HOST_SOURCE_ROOT}/ntos")
include_directories(${MMCC_KERNEL_ROOT} ${CMAKE_CURRENT_SOURCE_DIR}/..)

add_subdirectory(nvs/core)
add_subdirectory(mm/bootstrap)
add_subdirectory(mm/copymemory)
add_subdirectory(mm/mdlcache)
add_subdirectory(mm/directcache)
add_subdirectory(mm/mdlmapuser)
add_subdirectory(mm/atomic)
add_subdirectory(mm/forcesectionclosed)
add_subdirectory(mm/imagesectionwait)
add_subdirectory(nvs/amd64)
add_subdirectory(nvs/arm)
add_subdirectory(nvs/arm64)
add_subdirectory(nvs/i386)

add_executable(mm_loongarch64_bootmap nvs/loongarch64/t_bootmap.c
    ${MMCC_KERNEL_ROOT}/mm/vad/vadtree.c
    ${MMCC_KERNEL_ROOT}/mm/arch/loongarch64/descriptor.c
    ${MMCC_KERNEL_ROOT}/mm/arch/loongarch64/root.c
    ${MMCC_KERNEL_ROOT}/mm/arch/loongarch64/pte.c
    ${MMCC_KERNEL_ROOT}/mm/arch/loongarch64/slot.c)
set(MM_IMAGE_HEADER "${REACTOS_HOST_SOURCE_ROOT}/sdk/include/ddk/ntimage.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${MM_IMAGE_HEADER}")
file(STRINGS "${MM_IMAGE_HEADER}" MM_IMAGE_CONSTANTS REGEX "^#define IMAGE_(FILE_MACHINE|SCN_MEM)_")
list(JOIN MM_IMAGE_CONSTANTS "\n" MM_IMAGE_CONSTANTS)
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/image_constants.h" CONTENT "${MM_IMAGE_CONSTANTS}\n")
target_include_directories(mm_loongarch64_bootmap PRIVATE ${CMAKE_CURRENT_BINARY_DIR}
    "${MMCC_KERNEL_ROOT}/../bootloader/arch/loongarch64/tests")
target_compile_definitions(mm_loongarch64_bootmap PRIVATE MM_HOST_TEST MI_ARCH_SOFT_RESERVED_BITS=2)
target_compile_options(mm_loongarch64_bootmap PRIVATE -Wall -Wextra -Werror -O1 -g)
if(NOT MSVC)
    target_compile_options(mm_loongarch64_bootmap PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(mm_loongarch64_bootmap PRIVATE -fsanitize=address,undefined)
endif()
add_test(NAME mm_loongarch64_bootmap COMMAND mm_loongarch64_bootmap)
add_subdirectory(pool)
add_subdirectory(cc)

add_test(NAME nvs.standalone
    COMMAND ${CMAKE_COMMAND} -DNVS_KERNEL_ROOT=${MMCC_KERNEL_ROOT}
            -P ${MMCC_KERNEL_ROOT}/mm/check-standalone.cmake)
add_test(NAME nvs.neutral
    COMMAND ${CMAKE_COMMAND} -DNVS_SOURCE_DIR=${MMCC_KERNEL_ROOT}/mm
            -P ${CMAKE_CURRENT_SOURCE_DIR}/nvs/check-neutral.cmake)
add_test(NAME nvs.backends
    COMMAND ${CMAKE_COMMAND} -DNVS_SOURCE_DIR=${MMCC_KERNEL_ROOT}/mm
            -P ${CMAKE_CURRENT_SOURCE_DIR}/nvs/check-backends.cmake)

foreach(RETIRED vmm vmm_backup cc_backup)
    add_test(NAME nvs.reject_${RETIRED}
        COMMAND ${CMAKE_COMMAND} -DNVS_CHECK_SOURCES=${MMCC_KERNEL_ROOT}/${RETIRED}/retired.c
                -P ${MMCC_KERNEL_ROOT}/mm/check-standalone.cmake)
    set_tests_properties(nvs.reject_${RETIRED} PROPERTIES WILL_FAIL TRUE)
endforeach()
