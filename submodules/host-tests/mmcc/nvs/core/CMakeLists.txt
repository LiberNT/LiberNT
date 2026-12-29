# PROJECT:     ReactOS host-native tests
# FILE:        submodules/host-tests/mmcc/nvs/core/CMakeLists.txt
# PURPOSE:     Shared memory manager host-test build configuration
#
# SPDX-FileCopyrightText: 2026 Ahmed ARIF
# SPDX-License-Identifier: GPL-3.0-only

cmake_minimum_required(VERSION 3.16)
project(mm_core_host_tests LANGUAGES C)
include(CTest)

set(CMAKE_C_STANDARD 11)
set(NVS_ROOT ${MMCC_KERNEL_ROOT}/mm)

set(MM_CORE
    ${NVS_ROOT}/core/pfndb.c
    ${NVS_ROOT}/core/pagetable.c
    ${NVS_ROOT}/core/mmsystem.c
    ${NVS_ROOT}/core/adopt.c
    ${NVS_ROOT}/pagefile/pagefile.c
    ${NVS_ROOT}/fault/fault.c
    ${NVS_ROOT}/vm/vmops.c
    ${NVS_ROOT}/vm/cfg.c
    ${NVS_ROOT}/vm/execwrite.c
    ${NVS_ROOT}/vm/writewatch.c
    ${NVS_ROOT}/vm/reset.c
    ${NVS_ROOT}/vm/large.c
    ${NVS_ROOT}/vm/awe.c
    ${NVS_ROOT}/vm/rotate.c
    ${NVS_ROOT}/ws/trim.c
    ${NVS_ROOT}/section/section.c
    ${NVS_ROOT}/section/fixup.c
    ${NVS_ROOT}/sys/sysregion.c
    ${NVS_ROOT}/sys/syspte.c
    ${NVS_ROOT}/sys/sysimage.c
    ${NVS_ROOT}/sys/kstack.c
    ${NVS_ROOT}/sys/iospace.c
    ${NVS_ROOT}/sys/mdl.c
    ${NVS_ROOT}/proc/process.c
    ${NVS_ROOT}/proc/clone.c
    ${NVS_ROOT}/vad/vadtree.c)

set(CC_ROOT ${NVS_ROOT}/../cc)
set(CC_ENGINE
    ${CC_ROOT}/engine/viewpool.c
    ${CC_ROOT}/engine/cachemap.c
    ${CC_ROOT}/engine/dirty.c
    ${CC_ROOT}/engine/bcb.c
    ${CC_ROOT}/engine/copy.c
    ${CC_ROOT}/engine/readahead.c)

set(MM_TESTS mmharness.c t_core.c t_vm.c t_fault_smp.c t_section.c t_noexec.c t_stress.c t_ccmm.c t_ntfile.c t_writeback.c t_ntpaging.c t_vad.c t_sys.c t_proc.c ../machine/machine.c ${CC_ENGINE} ${CC_ROOT}/api/ccclose.c ${CC_ROOT}/api/ccmap.c ${CC_ROOT}/backing/mmbacking.c ${NVS_ROOT}/nt/ntfileio.c ${NVS_ROOT}/nt/ntpagingio.c)
list(APPEND MM_TESTS t_async.c t_large.c t_lockrun.c t_awe.c t_clone.c t_session.c ${NVS_ROOT}/nt/ntsession.c ${CC_ROOT}/api/ccflush.c)
list(APPEND MM_TESTS ${NVS_ROOT}/nt/ntprotect.c)
list(APPEND MM_TESTS ${NVS_ROOT}/nt/ntmapping.c ${NVS_ROOT}/nt/nttruncate.c)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/protectmdl.inc SOURCE ${NVS_ROOT}/nt/ntmdl.c
    FUNCTIONS MiMdlPages MmProtectMdlSystemAddress)
set_source_files_properties(t_protectmdl.c PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}")
list(APPEND MM_TESTS t_protectmdl.c ${CMAKE_CURRENT_BINARY_DIR}/protectmdl.inc)
list(APPEND MM_TESTS t_highmem.c t_fixup.c t_viewcharge.c t_imagecache.c)

set(LXCORE_SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/linux/lxcore)
set(LXCORE_HOST ${CMAKE_CURRENT_SOURCE_DIR}/../../../lxcore)
set(LXCORE_COPY ${CMAKE_CURRENT_BINARY_DIR}/lxcore)
add_custom_command(OUTPUT ${LXCORE_COPY}/mm.c ${LXCORE_COPY}/lxcore.h
    COMMAND ${CMAKE_COMMAND} -E copy ${LXCORE_SOURCE}/mm.c ${LXCORE_COPY}/mm.c
    COMMAND ${CMAKE_COMMAND} -E copy ${LXCORE_HOST}/lxcore.h ${LXCORE_COPY}/lxcore.h
    DEPENDS ${LXCORE_SOURCE}/mm.c ${LXCORE_HOST}/lxcore.h)
set(LXCORE_TESTS ${LXCORE_HOST}/t_lxmm.c ${LXCORE_HOST}/lxshim.c ${LXCORE_COPY}/mm.c)
set_source_files_properties(${LXCORE_TESTS} PROPERTIES
    INCLUDE_DIRECTORIES "${LXCORE_HOST};${CMAKE_CURRENT_SOURCE_DIR};${LXCORE_SOURCE};${LXCORE_SOURCE}/arm64")
set_source_files_properties(${LXCORE_COPY}/mm.c PROPERTIES COMPILE_OPTIONS -Wno-clobbered)
set_source_files_properties(${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/rtl/rbtree.c PROPERTIES
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/../../../rtl/include")
list(APPEND MM_TESTS ${LXCORE_TESTS} ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/rtl/rbtree.c)

set(MM_AREAS pfn pagetable vad vm large lockrun awe clone session fault fault_smp paging section image fixup viewcharge imagecache noexec stress ccmm ntfile writeback ntpaging async sys process reclaim highmem lxmm)

include(${NVS_ROOT}/check-standalone.cmake)
nvs_assert_standalone(${MM_CORE} ${CC_ENGINE})

# Apple ld has no --wrap. Give the VAD definitions their real names and
# expose the same test wrappers under the names used by the callers.
if(APPLE)
    set_property(SOURCE ${NVS_ROOT}/vad/vadtree.c APPEND PROPERTY COMPILE_DEFINITIONS
        MiVadInsert=__real_MiVadInsert MiVadNext=__real_MiVadNext)
    set_property(SOURCE t_proc.c APPEND PROPERTY COMPILE_DEFINITIONS __wrap_MiVadInsert=MiVadInsert)
    set_property(SOURCE t_vm.c APPEND PROPERTY COMPILE_DEFINITIONS __wrap_MiVadNext=MiVadNext)
endif()

function(mm_test_variant NAME ARCH MACHINE)
    add_executable(${NAME} ${MM_TESTS} ${MM_CORE}
        ${NVS_ROOT}/arch/${ARCH}/pte.c ${NVS_ROOT}/arch/${ARCH}/descriptor.c)
    if(EXISTS ${NVS_ROOT}/arch/${ARCH}/root.c)
        target_sources(${NAME} PRIVATE ${NVS_ROOT}/arch/${ARCH}/root.c)
    endif()
    target_compile_definitions(${NAME} PRIVATE MM_HOST_TEST MM_HOST_ALLOC_TEST CC_HOST_TEST ${MACHINE} ${ARGN})
    target_include_directories(${NAME} PRIVATE ${NVS_ROOT}/.. ${NVS_ROOT}/arch/${ARCH})
    target_compile_options(${NAME} PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-multichar -g)
    find_package(Threads REQUIRED)
    target_link_libraries(${NAME} PRIVATE Threads::Threads)
    if(NOT APPLE)
        target_link_options(${NAME} PRIVATE -Wl,--wrap=MiVadInsert -Wl,--wrap=MiVadNext)
    endif()
    foreach(AREA ${MM_AREAS})
        add_test(NAME ${NAME}.${AREA} COMMAND ${NAME} ${AREA})
    endforeach()
endfunction()

mm_test_variant(mm_loongarch64 loongarch64 MACHINE_LOONGARCH64 MI_ARCH_SOFT_RESERVED_BITS=2)
target_compile_options(mm_loongarch64 PRIVATE -O2)

mm_test_variant(mm_arm64 arm64 MACHINE_ARM64)
target_compile_options(mm_arm64 PRIVATE -O2)

mm_test_variant(mm_amd64 amd64 MACHINE_AMD64)
target_compile_options(mm_amd64 PRIVATE -O2)

mm_test_variant(mm_i386 i386 MACHINE_I386 MI_ARCH_PTE_BYTES=4)
target_compile_options(mm_i386 PRIVATE -O2)

mm_test_variant(mm_arm arm MACHINE_ARM MI_ARCH_PTE_BYTES=4 MI_ARCH_SOFT_RESERVED_BITS=2
    ARM_LOADER_KSEG0_BASE=0x80000000UL ARM_LOADER_KSEG0_SIZE=0x3C000000UL)
target_compile_options(mm_arm PRIVATE -O2)

mm_test_variant(mm_amd64_highmem amd64 MACHINE_AMD64 MACHINE_HIGHMEM)
target_compile_options(mm_amd64_highmem PRIVATE -O2)

mm_test_variant(mm_loongarch64_asan loongarch64 MACHINE_LOONGARCH64 MI_ARCH_SOFT_RESERVED_BITS=2 TEST_LIGHT)
target_compile_options(mm_loongarch64_asan PRIVATE -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(mm_loongarch64_asan PRIVATE -fsanitize=address,undefined)

mm_test_variant(mm_arm64_asan arm64 MACHINE_ARM64 TEST_LIGHT)
target_compile_options(mm_arm64_asan PRIVATE -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(mm_arm64_asan PRIVATE -fsanitize=address,undefined)

mm_test_variant(mm_arm64_tsan arm64 MACHINE_ARM64 TEST_LIGHT)
target_compile_options(mm_arm64_tsan PRIVATE -O1 -fsanitize=thread)
target_link_options(mm_arm64_tsan PRIVATE -fsanitize=thread)

mm_test_variant(mm_amd64_asan amd64 MACHINE_AMD64 TEST_LIGHT)
target_compile_options(mm_amd64_asan PRIVATE -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(mm_amd64_asan PRIVATE -fsanitize=address,undefined)

mm_test_variant(mm_amd64_tsan amd64 MACHINE_AMD64 TEST_LIGHT)
target_compile_options(mm_amd64_tsan PRIVATE -O1 -fsanitize=thread)
target_link_options(mm_amd64_tsan PRIVATE -fsanitize=thread)
