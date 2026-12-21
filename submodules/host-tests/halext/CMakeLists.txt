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

host_extract(${CMAKE_CURRENT_BINARY_DIR}/loongarch_reset.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/hal/halloongarch64/stubs.c FUNCTIONS HalReturnToFirmware)
add_executable(halext_loongarch_reset t_loongarch_reset.c ${CMAKE_CURRENT_BINARY_DIR}/loongarch_reset.h
    ${CMAKE_CURRENT_BINARY_DIR}/firmware_reset_types.h ${CMAKE_CURRENT_BINARY_DIR}/efi_reset_defines.h)
target_include_directories(halext_loongarch_reset PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME halext.loongarch_reset COMMAND halext_loongarch_reset)

set(LA64_DMA_DIR ${REACTOS_HOST_SOURCE_ROOT}/hal/halloongarch64)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/la64_topology.h SOURCE ${LA64_DMA_DIR}/halp.h
    BLOCKS "#define HALP_LA64_DMA_MAX_WINDOWS" "} HALP_LA64_DMA_TOPOLOGY;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/la64_dma.h SOURCE ${LA64_DMA_DIR}/dma.c
    BLOCKS "#define HALP_LA64_DMA_SIGNATURE" "static ULONG64 HalpLa64HighestRamAddress;"
    FUNCTIONS HalpLa64DmaLimit HalpLa64DmaTranslate HalpLa64Adapter HalpLa64MdlOffset HalpLa64MdlFragment
              HalpLa64DmaNeedsBounce HalpLa64PoolPage HalpLa64ReservePages HalpLa64ReleasePage HalpLa64QueueWait
              HalpLa64DispatchDma HalpLa64SubmitDma HalpLa64RunWaiters HalpLa64CountFragments HalpLa64ListSize HalpLa64StartChannel HalpLa64StartList
              HalpLa64PutScatterGatherList)
host_c_test(NAME halext.loongarch_dma SOURCE t_loongarch_dma.c
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/la64_topology.h ${CMAKE_CURRENT_BINARY_DIR}/la64_dma.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
