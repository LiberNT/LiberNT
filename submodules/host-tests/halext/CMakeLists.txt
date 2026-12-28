# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     HAL extension host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(HALEXT_ARMCOMMON ${REACTOS_HOST_SOURCE_ROOT}/ntos/hal/armcommon)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/timer_select.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/hal/halext.h
    BLOCKS "typedef struct _HAL_ARM64_TIMER" "#define HAL_ARM64_BUGCHECK_NO_TIMER")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/timer_select_code.h SOURCE ${HALEXT_ARMCOMMON}/timer.c
    FROM "#define HALP_GENERIC_TIMER_VECTOR")
add_executable(halext_timer_select t_timer_select.c ${CMAKE_CURRENT_BINARY_DIR}/timer_select.h
    ${CMAKE_CURRENT_BINARY_DIR}/timer_select_code.h)
target_compile_options(halext_timer_select PRIVATE -std=gnu11 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function
    -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(halext_timer_select PRIVATE -fsanitize=address,undefined)
target_include_directories(halext_timer_select PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME halext.timer_select COMMAND halext_timer_select)

set(HALEXT_TEGRA30 ${REACTOS_HOST_SOURCE_ROOT}/hal/halext/tegra30)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/tegra30_timer_defines.h SOURCE ${HALEXT_TEGRA30}/tegra30.h
    BLOCKS "#define TEGRA30_CSRT_VENDOR_NVDA" "#define TEGRA30_CLOCK_COUNT")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/tegra30_timer_counter.h SOURCE ${HALEXT_TEGRA30}/tegra30_timer.c
    BLOCKS "static volatile LONG64 Tegra30CounterBase" "/* End of the counter. */")
add_executable(halext_tegra30_timer t_tegra30_timer.c ${CMAKE_CURRENT_BINARY_DIR}/tegra30_timer_defines.h
    ${CMAKE_CURRENT_BINARY_DIR}/tegra30_timer_counter.h)
target_compile_options(halext_tegra30_timer PRIVATE -std=gnu11 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function
    -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(halext_tegra30_timer PRIVATE -fsanitize=address,undefined)
target_include_directories(halext_tegra30_timer PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME halext.tegra30_timer COMMAND halext_tegra30_timer)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/madt_gicc_types.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/arm64/acpi.h
    BLOCKS "typedef struct _ARM64_ACPI_MADT_SUBTABLE" "} ARM64_ACPI_MADT,"
           "typedef struct _ARM64_ACPI_MADT_GENERIC_INTERRUPT" "} ARM64_ACPI_MADT_GENERIC_INTERRUPT,")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/madt_gicc_code.h SOURCE ${HALEXT_ARMCOMMON}/acpi/arm64.c
    FUNCTIONS HalpReadUnalignedU64 HalpArm64ParseMadtGicc)
add_executable(halext_madt_gicc t_madt_gicc.c ${CMAKE_CURRENT_BINARY_DIR}/madt_gicc_types.h
    ${CMAKE_CURRENT_BINARY_DIR}/madt_gicc_code.h)
target_compile_options(halext_madt_gicc PRIVATE -std=gnu11 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function
    -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(halext_madt_gicc PRIVATE -fsanitize=address,undefined)
target_include_directories(halext_madt_gicc PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME halext.madt_gicc COMMAND halext_madt_gicc)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_parking_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/hal/arm/start.c
    BLOCKS "static const HAL_ARM64_PROCESSOR_START *HalpArmProcessorStart;"
           "C_ASSERT(FIELD_OFFSET(HALP_ARM_PARKING_MAILBOX, JumpAddressLow) == 8);"
    FUNCTIONS HalpArmWriteParkingMailbox HalpArmStartParkedProcessor HalStartNextProcessor)
add_executable(halext_arm_parking t_arm_parking.c ${CMAKE_CURRENT_BINARY_DIR}/arm_parking_code.h)
target_compile_options(halext_arm_parking PRIVATE -std=gnu11 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function
    -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(halext_arm_parking PRIVATE -fsanitize=address,undefined)
target_include_directories(halext_arm_parking PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME halext.arm_parking COMMAND halext_arm_parking)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/firmware_reset_types.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/ndk/haltypes.h
    BLOCKS "typedef enum _FIRMWARE_REENTRY" "} FIRMWARE_REENTRY,")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/firmware_reset_extension.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/hal/halext.h
    BLOCKS "typedef struct _HAL_ARM64_SYSTEM_RESET" "} HAL_ARM64_SYSTEM_RESET,")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/firmware_reset_code.h SOURCE ${HALEXT_ARMCOMMON}/halarm64.c
    FUNCTIONS HalReturnToFirmware)
add_executable(halext_firmware_reset t_firmware_reset.c ${CMAKE_CURRENT_BINARY_DIR}/firmware_reset_types.h
    ${CMAKE_CURRENT_BINARY_DIR}/firmware_reset_extension.h ${CMAKE_CURRENT_BINARY_DIR}/firmware_reset_code.h)
target_compile_options(halext_firmware_reset PRIVATE -std=gnu11 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function
    -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(halext_firmware_reset PRIVATE -fsanitize=address,undefined)
target_include_directories(halext_firmware_reset PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME halext.firmware_reset COMMAND halext_firmware_reset)

set(HALEXT_EFI ${REACTOS_HOST_SOURCE_ROOT}/hal/arch/common)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/efi_reset_types.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/arc/arc.h
    BLOCKS "typedef struct _VIRTUAL_EFI_RUNTIME_SERVICES" "} VIRTUAL_EFI_RUNTIME_SERVICES,")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/efi_reset_defines.h SOURCE ${HALEXT_EFI}/include/halefi.h
    BLOCKS "#define HALP_EFI_ARGUMENTS" "#define HALP_EFI_RESET_SHUTDOWN")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/efi_reset_code.h SOURCE ${HALEXT_EFI}/generic/efi.c
    BLOCKS "#define HALP_EFI_ERROR(Code)" "#define HALP_EFI_NOT_FOUND"
           "static VIRTUAL_EFI_RUNTIME_SERVICES HalpEfiRuntimeServices;" "static LONG HalpEfiRuntimeFaulted;"
    FUNCTIONS HalpEfiCall HalpEfiResetSystem)
add_executable(halext_efi_reset t_efi_reset.c ${CMAKE_CURRENT_BINARY_DIR}/efi_reset_types.h
    ${CMAKE_CURRENT_BINARY_DIR}/efi_reset_defines.h ${CMAKE_CURRENT_BINARY_DIR}/efi_reset_code.h)
target_compile_options(halext_efi_reset PRIVATE -std=gnu11 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function
    -Wno-unused-variable -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(halext_efi_reset PRIVATE -fsanitize=address,undefined)
target_include_directories(halext_efi_reset PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME halext.efi_reset COMMAND halext_efi_reset)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/real_time_clock_types.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/hal/halrtc.h
    BLOCKS "typedef struct _HAL_ARM64_REAL_TIME_CLOCK" "} HAL_ARM64_REAL_TIME_CLOCK,")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/real_time_clock_code.h SOURCE ${HALEXT_ARMCOMMON}/halarm64.c
    FUNCTIONS HalpArm64QueryRegisteredClock HalpArm64SetRegisteredClock HalQueryRealTimeClock HalSetRealTimeClock)
add_executable(halext_real_time_clock t_real_time_clock.c ${CMAKE_CURRENT_BINARY_DIR}/real_time_clock_types.h
    ${CMAKE_CURRENT_BINARY_DIR}/real_time_clock_code.h)
target_compile_options(halext_real_time_clock PRIVATE -std=gnu11 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function
    -Wno-unused-variable -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(halext_real_time_clock PRIVATE -fsanitize=address,undefined)
target_include_directories(halext_real_time_clock PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME halext.real_time_clock COMMAND halext_real_time_clock)

set(HAL_GENERIC ${REACTOS_HOST_SOURCE_ROOT}/ntos/hal/generic)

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
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mcfg_range.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/hal/halext.h
    BLOCKS "typedef struct _HAL_ACPI_MCFG_RANGE" "} HAL_ACPI_MCFG_RANGE,")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mcfg_query.h SOURCE ${HALEXT_ARMCOMMON}/halext.c
    FUNCTIONS HalpArm64GetMcfgRangeCount HalpArm64GetMcfgRange)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/bcm2712_ecam.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/hal/halext/bcm2712/bcm2712_pci.c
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
host_extract(${CMAKE_CURRENT_BINARY_DIR}/acpi_desc.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/drivers/acpi/acpi.h
    BLOCKS "typedef struct _DESCRIPTION_HEADER" "typedef DESCRIPTION_HEADER *PDESCRIPTION_HEADER;")
hal_generic_test(acpi_cache acpi_cache.h acpi_desc.h)
target_sources(halext_acpi_cache PRIVATE ${HALEXT_EFI}/acpi/acpival.c)
target_compile_options(halext_acpi_cache PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/../acpival/shim.h)
target_include_directories(halext_acpi_cache PRIVATE ${HALEXT_EFI}/include ${REACTOS_HOST_SOURCE_ROOT}/sdk/include)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/root_types.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/hal/acpi_pci.h
    BLOCKS "typedef struct _HAL_ACPI_PCI_WINDOW" "} HAL_ACPI_PCI_ROOT_INFO,")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/roots.h SOURCE ${HAL_GENERIC}/pci/roots.c
    FROM "#define HALP_MAX_PCI_ROOTS")
hal_generic_test(roots root_types.h roots.h)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/madt_cpu.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/hal/halx86/acpi/madt.c
    FUNCTIONS HalpMadtRegisterProcessor)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/madt_faults.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/hal/acpifault.h
    BLOCKS "typedef enum _HALP_ACPI_FAULT_REASON" "} HALP_ACPI_FAULT_REASON;")
hal_generic_test(madt_x86 acpi_desc.h madt_cpu.h madt_faults.h)
target_include_directories(halext_madt_x86 PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/hal/halx86/include)

set(HALX86 ${REACTOS_HOST_SOURCE_ROOT}/hal/halx86)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/dma_grow_item.h SOURCE ${HALX86}/include/haldma.h
    BLOCKS "typedef struct _GROW_WORK_ITEM" "} GROW_WORK_ITEM")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/dma_map_registers_code.h SOURCE ${HALX86}/generic/dma.c
    BLOCKS "#define MAX_MAP_REGISTERS" "#define TAG_DMA"
    FUNCTIONS HalpMapRegisterNeedsGap HalpMapRegisterEntriesNeeded HalpGrowMapBuffers HalpDmaAllocateMasterAdapter
              HalpTakeMapRegisters? HalpReserveMapRegisters? HalpFreeMapRegisters? HalpGrowMapBufferWorker
              HalAllocateAdapterChannel IoFreeAdapterChannel IoFreeMapRegisters)
add_executable(halext_dma_map_registers t_dma_map_registers.c ${CMAKE_CURRENT_BINARY_DIR}/dma_grow_item.h
    ${CMAKE_CURRENT_BINARY_DIR}/dma_map_registers_code.h)
target_compile_options(halext_dma_map_registers PRIVATE -std=gnu11 -g -Wall -Wextra -Wno-unused-parameter
    -Wno-unused-function -Wno-multichar -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(halext_dma_map_registers PRIVATE -fsanitize=address,undefined)
target_include_directories(halext_dma_map_registers PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
foreach(Case grow parked reserved_buffer adapter_gone free_once)
    add_test(NAME halext.dma_map_registers.${Case} COMMAND halext_dma_map_registers ${Case})
    set_tests_properties(halext.dma_map_registers.${Case} PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
endforeach()
