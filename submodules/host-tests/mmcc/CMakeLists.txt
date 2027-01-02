# PROJECT:     ReactOS host-native tests
# FILE:        submodules/host-tests/mmcc/CMakeLists.txt
# PURPOSE:     Memory and cache manager host-test configuration
#
# SPDX-FileCopyrightText: 2026 Ahmed ARIF
# SPDX-License-Identifier: GPL-3.0-only

set(MMCC_KERNEL_ROOT "${LIBERNT_HOST_SOURCE_ROOT}/ntos")
include_directories(${MMCC_KERNEL_ROOT} ${CMAKE_CURRENT_SOURCE_DIR}/..)

add_subdirectory(nvs/core)
add_subdirectory(mm)
add_subdirectory(mm/bootstrap)
add_subdirectory(mm/mdlcache)
add_subdirectory(mm/mdlmapuser)
add_subdirectory(mm/pagefileinit)
add_subdirectory(mm/atomic)
add_subdirectory(mm/forcesectionclosed)
add_subdirectory(mm/imagesectionwait)
add_subdirectory(mm/imageprotection)
add_subdirectory(mm/physicalruns)
add_subdirectory(nvs/amd64)
add_subdirectory(nvs/arm)
add_subdirectory(nvs/arm64)
add_subdirectory(nvs/i386)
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
