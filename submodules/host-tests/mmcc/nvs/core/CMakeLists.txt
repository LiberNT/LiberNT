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

set(MM_TESTS main.c mmharness.c t_core.c t_vm.c t_fault_smp.c t_section.c t_noexec.c t_stress.c t_ccmm.c t_ntfile.c t_writeback.c t_ntpaging.c t_vad.c t_sys.c t_proc.c ../machine/machine.c ${CC_ENGINE} ${CC_ROOT}/api/ccclose.c ${CC_ROOT}/api/ccmap.c ${CC_ROOT}/backing/mmbacking.c ${NVS_ROOT}/nt/ntfileio.c ${NVS_ROOT}/nt/ntpagingio.c)
list(APPEND MM_TESTS t_async.c t_large.c t_lockrun.c t_awe.c t_clone.c t_session.c ${NVS_ROOT}/nt/ntsession.c ${CC_ROOT}/api/ccflush.c)
list(APPEND MM_TESTS ${NVS_ROOT}/nt/ntprotect.c)
list(APPEND MM_TESTS ${NVS_ROOT}/nt/ntmapping.c ${NVS_ROOT}/nt/nttruncate.c)
list(APPEND MM_TESTS t_highmem.c t_fixup.c t_viewcharge.c t_imagecache.c)

set(MM_AREAS pfn pagetable vad vm large lockrun awe clone session fault fault_smp paging section image fixup viewcharge imagecache noexec stress ccmm ntfile writeback ntpaging async sys process reclaim highmem)

if(APPLE)
    set_source_files_properties(${NVS_ROOT}/vad/vadtree.c PROPERTIES COMPILE_OPTIONS "-UMiVadInsert;-UMiVadNext")
endif()

include(${NVS_ROOT}/check-standalone.cmake)
nvs_assert_standalone(${MM_CORE} ${CC_ENGINE})

list(APPEND MM_TESTS ${CC_ROOT}/api/cccopy.c)
set_source_files_properties(${CC_ROOT}/api/cccopy.c PROPERTIES COMPILE_OPTIONS "-include;${CMAKE_CURRENT_SOURCE_DIR}/ntcopyshim.h")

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
    if(APPLE)
        # ld64 has no --wrap: rename the callers and alias __real_ to the definition in vadtree.c
        target_compile_definitions(${NAME} PRIVATE MiVadInsert=__wrap_MiVadInsert MiVadNext=__wrap_MiVadNext)
        target_link_options(${NAME} PRIVATE
            -Wl,-alias,_MiVadInsert,___real_MiVadInsert -Wl,-alias,_MiVadNext,___real_MiVadNext)
    else()
        target_link_options(${NAME} PRIVATE -Wl,--wrap=MiVadInsert -Wl,--wrap=MiVadNext)
    endif()
    foreach(AREA ${MM_AREAS})
        add_test(NAME ${NAME}.${AREA} COMMAND ${NAME} ${AREA})
    endforeach()
endfunction()

# The Linux memory of lxcore runs on a library of the memory manager, which keeps its own names and types to itself
set(LXCORE_TESTS ${CMAKE_CURRENT_SOURCE_DIR}/../../../lxcore)
function(mm_lxcore_variant NAME ARCH OPTIONS MACHINE)
    set(WORLD ${NAME}_world)
    add_library(${WORLD} SHARED EXCLUDE_FROM_ALL ${LXCORE_TESTS}/world.c mmharness.c ../machine/machine.c ${NVS_ROOT}/nt/ntprotect.c
        ${MM_CORE} ${NVS_ROOT}/arch/${ARCH}/pte.c ${NVS_ROOT}/arch/${ARCH}/descriptor.c)
    if(EXISTS ${NVS_ROOT}/arch/${ARCH}/root.c)
        target_sources(${WORLD} PRIVATE ${NVS_ROOT}/arch/${ARCH}/root.c)
    endif()
    target_compile_definitions(${WORLD} PRIVATE MM_HOST_TEST CC_HOST_TEST ${MACHINE} ${ARGN})
    target_include_directories(${WORLD} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${NVS_ROOT}/.. ${NVS_ROOT}/arch/${ARCH})
    target_compile_options(${WORLD} PRIVATE -fvisibility=hidden -Wall -Wextra -Wno-unused-parameter -Wno-multichar -g ${OPTIONS})
    find_package(Threads REQUIRED)
    target_link_libraries(${WORLD} PRIVATE Threads::Threads ${OPTIONS})
    if("${OPTIONS}" MATCHES "undefined")
        # CONTAINING_RECORD of the kernel headers takes the address of a field of a null pointer
        list(APPEND OPTIONS -fno-sanitize=null)
    endif()
    host_c_test(NAME ${NAME}.lxmm SOURCE ${LXCORE_TESTS}/t_lxmm.c SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/rbtree.c
        COMPONENT lxcore INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl OPTIONS ${OPTIONS} LIBS ${WORLD} Threads::Threads ${OPTIONS}
        TIMEOUT 600)
endfunction()

mm_test_variant(mm_arm64 arm64 MACHINE_ARM64)
target_compile_options(mm_arm64 PRIVATE -O2)
mm_lxcore_variant(mm_arm64 arm64 -O2 MACHINE_ARM64)

mm_test_variant(mm_amd64 amd64 MACHINE_AMD64)
target_compile_options(mm_amd64 PRIVATE -O2)
mm_lxcore_variant(mm_amd64 amd64 -O2 MACHINE_AMD64)

mm_test_variant(mm_i386 i386 MACHINE_I386 MI_ARCH_PTE_BYTES=4)
target_compile_options(mm_i386 PRIVATE -O2)
mm_lxcore_variant(mm_i386 i386 -O2 MACHINE_I386 MI_ARCH_PTE_BYTES=4)

mm_test_variant(mm_arm arm MACHINE_ARM MI_ARCH_PTE_BYTES=4 MI_ARCH_SOFT_RESERVED_BITS=2
    ARM_LOADER_KSEG0_BASE=0x80000000UL ARM_LOADER_KSEG0_SIZE=0x3C000000UL)
target_compile_options(mm_arm PRIVATE -O2)
mm_lxcore_variant(mm_arm arm -O2 MACHINE_ARM MI_ARCH_PTE_BYTES=4 MI_ARCH_SOFT_RESERVED_BITS=2
    ARM_LOADER_KSEG0_BASE=0x80000000UL ARM_LOADER_KSEG0_SIZE=0x3C000000UL)

mm_test_variant(mm_amd64_highmem amd64 MACHINE_AMD64 MACHINE_HIGHMEM)
target_compile_options(mm_amd64_highmem PRIVATE -O2)
mm_lxcore_variant(mm_amd64_highmem amd64 -O2 MACHINE_AMD64 MACHINE_HIGHMEM)

mm_test_variant(mm_arm64_asan arm64 MACHINE_ARM64 TEST_LIGHT)
target_compile_options(mm_arm64_asan PRIVATE -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(mm_arm64_asan PRIVATE -fsanitize=address,undefined)
mm_lxcore_variant(mm_arm64_asan arm64 "-O1;-fsanitize=address,undefined;-fno-omit-frame-pointer" MACHINE_ARM64 TEST_LIGHT)

mm_test_variant(mm_arm64_tsan arm64 MACHINE_ARM64 TEST_LIGHT)
target_compile_options(mm_arm64_tsan PRIVATE -O1 -fsanitize=thread)
target_link_options(mm_arm64_tsan PRIVATE -fsanitize=thread)
mm_lxcore_variant(mm_arm64_tsan arm64 "-O1;-fsanitize=thread" MACHINE_ARM64 TEST_LIGHT)

mm_test_variant(mm_amd64_asan amd64 MACHINE_AMD64 TEST_LIGHT)
target_compile_options(mm_amd64_asan PRIVATE -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(mm_amd64_asan PRIVATE -fsanitize=address,undefined)
mm_lxcore_variant(mm_amd64_asan amd64 "-O1;-fsanitize=address,undefined;-fno-omit-frame-pointer" MACHINE_AMD64 TEST_LIGHT)

mm_test_variant(mm_amd64_tsan amd64 MACHINE_AMD64 TEST_LIGHT)
target_compile_options(mm_amd64_tsan PRIVATE -O1 -fsanitize=thread)
target_link_options(mm_amd64_tsan PRIVATE -fsanitize=thread)
mm_lxcore_variant(mm_amd64_tsan amd64 "-O1;-fsanitize=thread" MACHINE_AMD64 TEST_LIGHT)
