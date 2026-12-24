#
# PROJECT:     LiberNT Radeon WDDM miniport
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Build radeon.sys (Linux 6.12 radeon Evergreen/NI core + softgpu_engine UEFI GOP shell)
# COPYRIGHT:   Copyright 2026 LiberNT Contributors
#

include(${REACTOS_SOURCE_DIR}/sdk/lib/drivers/softgpu/softgpu.cmake)
spec2def(radeon.sys ${SOFTGPU_ENGINE_SPEC} ADD_IMPORTLIB)

set(RADEON_UPSTREAM ${CMAKE_CURRENT_SOURCE_DIR}/upstream)

list(APPEND RADEON_CORE_SOURCE
    glue/radeon_glue.c
    glue/radeon_dce5_mode.c
    glue/radeon_stubs.c
    upstream/radeon_drv.c
    upstream/radeon_device.c
    upstream/radeon_asic.c
    upstream/radeon_kms.c
    upstream/radeon_atombios.c
    upstream/atom.c
    upstream/radeon_fence.c
    upstream/radeon_ttm.c
    upstream/radeon_object.c
    upstream/radeon_gart.c
    upstream/radeon_gem.c
    upstream/radeon_ring.c
    upstream/radeon_irq_kms.c
    upstream/radeon_cs.c
    upstream/radeon_bios.c
    upstream/radeon_benchmark.c
    upstream/radeon_test.c
    upstream/radeon_clocks.c
    upstream/radeon_semaphore.c
    upstream/radeon_sa.c
    upstream/radeon_vm.c
    upstream/radeon_ucode.c
    upstream/radeon_ib.c
    upstream/radeon_sync.c
    upstream/r600.c
    upstream/r600_cs.c
    upstream/r600_dma.c
    upstream/rv770.c
    upstream/rv770_dma.c
    upstream/evergreen.c
    upstream/evergreen_cs.c
    upstream/evergreen_dma.c
    upstream/ni.c
    upstream/ni_dma.c
    upstream/radeon_uvd.c
    upstream/uvd_v1_0.c
    upstream/uvd_v2_2.c
    upstream/uvd_v3_1.c)

add_library(radeon_core ${RADEON_CORE_SOURCE})
add_dependencies(radeon_core bugcodes xdk)
target_compile_definitions(radeon_core PRIVATE __KERNEL__)
target_link_libraries(radeon_core PUBLIC drm_core)
target_include_directories(radeon_core PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/glue
    ${RADEON_UPSTREAM}/generated
    ${RADEON_UPSTREAM})

if(NOT MSVC)
    target_compile_options(radeon_core PRIVATE
        -O2
        -fno-sanitize=all
        -include ${CMAKE_CURRENT_SOURCE_DIR}/glue/radeon_compat.h
        -Wno-unused-function
        -Wno-unused-variable
        -Wno-unused-but-set-variable
        -Wno-override-init
        -Wno-initializer-overrides
        -Wno-sign-compare
        -Wno-missing-field-initializers
        -Wno-format
        -Wno-switch
        -Wno-enum-conversion
        -Wno-tautological-compare
        -Wno-constant-logical-operand
        -Wno-pointer-arith
        -Wno-pointer-sign)
endif()

add_softgpu_engine(radeon_softgpu DEFINITIONS
    SOFTGPU_PLATFORM_HARDWARE_3D=1
    SOFTGPU_PLATFORM_PRIVATE_ESCAPE=1
    SOFTGPU_PLATFORM_DEVICE_CONTEXT=1)

list(APPEND SOURCE
    radeon_escape.c
    platform_radeon.c)

add_library(radeon MODULE
    ${SOURCE}
    radeon.rc
    ${CMAKE_CURRENT_BINARY_DIR}/radeon.def)

set_module_type(radeon kernelmodedriver)
if(NOT MSVC)
    target_compile_options(radeon_softgpu PRIVATE -O2 -fno-sanitize=all)
    target_compile_options(radeon PRIVATE -O2 -fno-sanitize=all)
endif()
target_link_libraries(radeon radeon_softgpu displib radeon_core drm_core linux_compat libcntpr ${PSEH_LIB})
add_importlibs(radeon ntoskrnl hal)
add_pch(radeon ${SOFTGPU_ENGINE_DIR}/softgpu.h "${SOURCE}")

if(NOT (ARCH STREQUAL "amd64" OR ARCH STREQUAL "loongarch64"))
    return()
endif()

add_cd_file(TARGET radeon DESTINATION reactos/system32/drivers FOR all)
add_driver_inf(radeon radeon.inf)
add_registry_inf(radeon_reg.inf)

add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/LICENCE.radeon.txt DESTINATION reactos/3rdParty NO_CAB FOR all)

file(GLOB RADEON_FW_FILES "${CMAKE_CURRENT_SOURCE_DIR}/fw/*.bin")
foreach(_fw ${RADEON_FW_FILES})
    add_cd_file(FILE ${_fw}
        DESTINATION reactos/system32/drivers/radeon NO_CAB FOR all)
endforeach()
