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
arm_hal_test(tegra30_timer SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/hal/halext/lib/halextlib.c)
arm_hal_test(madt_gicc)
arm_hal_test(arm_parking)
arm_hal_test(firmware_reset)
arm_hal_test(efi_reset)
arm_hal_test(msi_requester)
arm_hal_test(real_time_clock SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ex/exrundown.c
    ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/calendar.c)

host_c_test(NAME halext.dma_map_registers SOURCE t_dma_map_registers.c COMPONENT lib_hal_generic
    CASES grow parked reserved_buffer adapter_gone free_once)

set(HALEXT_ARMCOMMON ${ArmHal})
set(HALEXT_EFI ${LIBERNT_HOST_SOURCE_ROOT}/hal/arch/common)
set(HAL_GENERIC ${LIBERNT_HOST_SOURCE_ROOT}/ntos/hal/generic)

function(hal_generic_test name)
    list(TRANSFORM ARGN PREPEND "${CMAKE_CURRENT_BINARY_DIR}/")
    add_executable(halext_${name} t_${name}.c ${ARGN})
    target_include_directories(halext_${name} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    target_compile_options(halext_${name} PRIVATE -Wall -Wextra -UNDEBUG -fsanitize=address,undefined -fno-sanitize-recover=all)
    target_link_options(halext_${name} PRIVATE -fsanitize=address,undefined)
    add_test(NAME halext.${name} COMMAND halext_${name})
endfunction()

host_extract(${CMAKE_CURRENT_BINARY_DIR}/ecam_types.h SOURCE ${HAL_GENERIC}/pci/ecam.h
    BLOCKS "#pragma pack(push, 1)" "#pragma pack(pop)"
           "#define HALP_ACPI_MAX_MCFG_ALLOCATIONS" "#define HALP_ACPI_MAX_MCFG_ALLOCATIONS"
           "#define HALP_ACPI_ECAM_COVERAGE_USED" "#define HALP_ACPI_ECAM_COVERAGE_ZERO_LENGTH")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/ecam_code.h SOURCE ${HAL_GENERIC}/pci/ecam.c
    FUNCTIONS HalpPciAccessEcam HalpPciDefaultSegment HalpAcpiAccessConfigEcam HalpPciTransferConfig)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mcfg.h SOURCE ${HAL_GENERIC}/acpi/phase0.c
    FUNCTIONS HalpInstallMcfg)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/dt_ecam.h SOURCE ${HALEXT_ARMCOMMON}/acpi/halacpi.c
    FUNCTIONS HalpAcpiMcfgFromDeviceTree HalpPhase0GetPciDataByOffsetArm64 HalpPhase0SetPciDataByOffsetArm64)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/config_api.h SOURCE ${HALEXT_ARMCOMMON}/halarm64.c
    FUNCTIONS HalGetPciConfigDataByOffset HalSetPciConfigDataByOffset HalGetBusDataByOffset HalSetBusDataByOffset)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mcfg_range.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/hal/halext.h
    BLOCKS "typedef struct _HAL_ACPI_MCFG_RANGE" "} HAL_ACPI_MCFG_RANGE,")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mcfg_query.h SOURCE ${HALEXT_ARMCOMMON}/halext.c
    FUNCTIONS HalpArm64GetMcfgRangeCount HalpArm64GetMcfgRange)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/bcm2712_ecam.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/hal/halext/bcm2712/bcm2712_pci.c
    FUNCTIONS Bcm2712PciAccessConfigSpace)
hal_generic_test(ecam dt_ecam.h mcfg.h ecam_types.h ecam_code.h config_api.h mcfg_range.h mcfg_query.h bcm2712_ecam.h)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_name_types.h SOURCE ${HAL_GENERIC}/pci/names.h
    BLOCKS "typedef struct _HALP_PCI_NAMES" "} HALP_PCI_NAMES;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_names.h SOURCE ${HAL_GENERIC}/pci/names.c
    FUNCTIONS HalpPciFindName HalpPciLookupNames)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/efi_call.h SOURCE ${HAL_GENERIC}/firmware.c
    FUNCTIONS HalpArchCallEfiRuntime)
hal_generic_test(firmware pci_name_types.h pci_names.h efi_call.h)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/hal_memory.h SOURCE ${HAL_GENERIC}/memory.c
    FUNCTIONS HalpAllocPhysicalMemory)
hal_generic_test(memory hal_memory.h)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_map.h SOURCE ${HAL_GENERIC}/pci/pciconfig.c
    FROM "#define HALP_ECAM_BUS_SIZE")
hal_generic_test(pci_map pci_map.h)

host_c_test(NAME halext.acpi_lookup SOURCE t_acpi_lookup.c COMPONENT lib_hal_smp
            SOURCES ${HALEXT_EFI}/acpi/acpival.c ${HALEXT_EFI}/acpi/lookup.c)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/acpi_cache.h SOURCE ${HAL_GENERIC}/acpi/tables.c
    FROM "C_ASSERT(sizeof(DESCRIPTION_HEADER)")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/acpi_desc.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/drivers/acpi/acpi.h
    BLOCKS "typedef struct _DESCRIPTION_HEADER" "typedef DESCRIPTION_HEADER *PDESCRIPTION_HEADER;")
hal_generic_test(acpi_cache acpi_cache.h acpi_desc.h)
target_sources(halext_acpi_cache PRIVATE ${HALEXT_EFI}/acpi/acpival.c)
target_compile_options(halext_acpi_cache PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/../acpival/shim.h)
target_include_directories(halext_acpi_cache PRIVATE ${HALEXT_EFI}/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/root_types.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/hal/acpi_pci.h
    BLOCKS "typedef struct _HAL_ACPI_PCI_WINDOW" "} HAL_ACPI_PCI_ROOT_INFO,")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/roots.h SOURCE ${HAL_GENERIC}/pci/roots.c
    FROM "#define HALP_MAX_PCI_ROOTS")
hal_generic_test(roots root_types.h roots.h)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/madt_cpu.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/hal/halx86/acpi/madt.c
    FUNCTIONS HalpMadtRegisterProcessor)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/madt_faults.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/hal/acpifault.h
    BLOCKS "typedef enum _HALP_ACPI_FAULT_REASON" "} HALP_ACPI_FAULT_REASON;")
hal_generic_test(madt_x86 acpi_desc.h madt_cpu.h madt_faults.h)
target_include_directories(halext_madt_x86 PRIVATE ${LIBERNT_HOST_SOURCE_ROOT}/hal/halx86/include)
