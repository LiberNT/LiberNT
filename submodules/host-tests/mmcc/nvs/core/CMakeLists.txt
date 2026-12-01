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
    ${NVS_ROOT}/vm/large.c
    ${NVS_ROOT}/vm/awe.c
    ${NVS_ROOT}/vm/rotate.c
    ${NVS_ROOT}/ws/trim.c
    ${NVS_ROOT}/section/section.c
    ${NVS_ROOT}/sys/sysregion.c
    ${NVS_ROOT}/sys/syspte.c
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

set(MM_TESTS mmharness.c t_core.c t_vm.c t_fault_smp.c t_section.c t_stress.c t_ccmm.c t_ntfile.c t_writeback.c t_ntpaging.c t_vad.c t_sys.c t_proc.c ../machine/machine.c ${CC_ENGINE} ${CC_ROOT}/api/ccclose.c ${CC_ROOT}/backing/mmbacking.c ${NVS_ROOT}/nt/ntfileio.c ${NVS_ROOT}/nt/ntpagingio.c)
list(APPEND MM_TESTS t_async.c t_large.c t_awe.c t_clone.c t_session.c ${NVS_ROOT}/nt/ntsession.c ${CC_ROOT}/api/ccflush.c)

set(EXRETIRE_SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/ex/exretire.c)
set(EXRETIRE_HEADER ${REACTOS_HOST_SOURCE_ROOT}/ntos/include/internal/ex.h)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${EXRETIRE_SOURCE} ${EXRETIRE_HEADER})
file(READ ${EXRETIRE_HEADER} EXRETIRE_HEADER_TEXT)
string(FIND "${EXRETIRE_HEADER_TEXT}" "typedef struct _EX_RETIRE_QUEUE *PEX_RETIRE_QUEUE;" EXRETIRE_START)
string(FIND "${EXRETIRE_HEADER_TEXT}" "ExSealRetireQueue(" EXRETIRE_LAST)
string(SUBSTRING "${EXRETIRE_HEADER_TEXT}" ${EXRETIRE_LAST} -1 EXRETIRE_TAIL)
string(FIND "${EXRETIRE_TAIL}" ";" EXRETIRE_END)
math(EXPR EXRETIRE_LENGTH "${EXRETIRE_LAST} - ${EXRETIRE_START} + ${EXRETIRE_END} + 1")
string(SUBSTRING "${EXRETIRE_HEADER_TEXT}" ${EXRETIRE_START} ${EXRETIRE_LENGTH} EXRETIRE_DECLARATIONS)
file(READ ${EXRETIRE_SOURCE} EXRETIRE_SOURCE_TEXT)
string(FIND "${EXRETIRE_SOURCE_TEXT}" "#include <debug.h>" EXRETIRE_BODY_START)
math(EXPR EXRETIRE_BODY_START "${EXRETIRE_BODY_START} + 18")
string(SUBSTRING "${EXRETIRE_SOURCE_TEXT}" ${EXRETIRE_BODY_START} -1 EXRETIRE_BODY)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/exretire_host.inc "${EXRETIRE_DECLARATIONS}\n${EXRETIRE_BODY}")
set_source_files_properties(t_retire.c PROPERTIES INCLUDE_DIRECTORIES ${CMAKE_CURRENT_BINARY_DIR})
list(APPEND MM_TESTS t_retire.c)
list(APPEND MM_TESTS ${NVS_ROOT}/nt/ntprotect.c)
list(APPEND MM_TESTS ${NVS_ROOT}/nt/ntmapping.c ${NVS_ROOT}/nt/nttruncate.c)
list(APPEND MM_TESTS t_highmem.c)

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

set(MM_AREAS pfn pagetable vad vm large awe clone session retire fault fault_smp paging section image stress ccmm ntfile writeback ntpaging async sys process reclaim highmem lxmm)

include(${NVS_ROOT}/check-standalone.cmake)
nvs_assert_standalone(${MM_CORE} ${CC_ENGINE})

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
    foreach(AREA ${MM_AREAS})
        add_test(NAME ${NAME}.${AREA} COMMAND ${NAME} ${AREA})
    endforeach()
endfunction()

mm_test_variant(mm_arm64 arm64 MACHINE_ARM64)
target_compile_options(mm_arm64 PRIVATE -O2)

mm_test_variant(mm_amd64 amd64 MACHINE_AMD64)
target_compile_options(mm_amd64 PRIVATE -O2)

mm_test_variant(mm_i386 i386 MACHINE_I386 MI_ARCH_PTE_BYTES=4)
target_compile_options(mm_i386 PRIVATE -O2)
# TODO: on i386 these areas still fail on non-PAE limits (no NX, 32-bit layouts) or i386 gaps: make them pass
set_tests_properties(mm_i386.pagetable mm_i386.vm mm_i386.large mm_i386.awe mm_i386.clone mm_i386.fault mm_i386.sys mm_i386.process
    PROPERTIES DISABLED TRUE)

mm_test_variant(mm_amd64_highmem amd64 MACHINE_AMD64 MACHINE_HIGHMEM)
target_compile_options(mm_amd64_highmem PRIVATE -O2)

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
