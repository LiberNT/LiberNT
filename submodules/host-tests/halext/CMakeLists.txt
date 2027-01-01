# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     HAL extension host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

# The HAL of the ARM kernels, with the include directories ntos/ntos.cmake gives it
set(ArmHal ${LIBERNT_HOST_SOURCE_ROOT}/ntos/hal/armcommon)
set(ArmHalIncludes ${LIBERNT_HOST_SOURCE_ROOT}/ntos/hal/arm64 ${ArmHal} ${ArmHal}/include ${ArmHal}/gic
    ${LIBERNT_HOST_SOURCE_ROOT}/hal/arch/common/include ${LIBERNT_BINARY_DIR}/hal/arch/common)
function(arm_hal_test Name)
    host_c_test(NAME halext.${Name} SOURCE t_${Name}.c COMPONENT ntoskrnl ARCH arm64 INCLUDES ${ArmHalIncludes} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
        DEFINES _NTHAL_ _NTHALDLL_ ${ARGN})
endfunction()
arm_hal_test(timer_select)
arm_hal_test(virtual_timer_mask)
arm_hal_test(tegra30_timer SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/hal/halext/lib/halextlib.c)
arm_hal_test(madt_gicc)
arm_hal_test(arm_parking)
arm_hal_test(firmware_reset)
arm_hal_test(efi_reset)
arm_hal_test(real_time_clock SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ex/exrundown.c
    ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/calendar.c)

host_c_test(NAME halext.dma_map_registers SOURCE t_dma_map_registers.c COMPONENT lib_hal_generic
    CASES grow parked reserved_buffer adapter_gone free_once)
