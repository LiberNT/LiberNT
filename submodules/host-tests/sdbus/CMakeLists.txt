# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     SD bus driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/sdbus_power_clock_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/sd/fdo.c
    FUNCTIONS SdBusPowerUpBus)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/sdbus_interrupt_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/sd/hotplug.c
    FUNCTIONS SdBusInterruptService)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/sdbus_response_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/sd/enum.c
    FUNCTIONS SdBusR6Status)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/sdbus_sdio_response_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/sd/sdio.c
    FUNCTIONS SdBusSdioR5Status
    BLOCKS "#define SDIO_R5_COM_CRC_ERROR       (1UL << 15)" "#define SDIO_R5_OUT_OF_RANGE        (1UL << 8)")
host_c_test(NAME sdbus.power_clock_order SOURCE t_power_clock_order.c COMPONENT sdbus
            INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}
            SOURCES ${CMAKE_CURRENT_BINARY_DIR}/sdbus_power_clock_code.h ${CMAKE_CURRENT_BINARY_DIR}/sdbus_interrupt_code.h
                    ${CMAKE_CURRENT_BINARY_DIR}/sdbus_response_code.h ${CMAKE_CURRENT_BINARY_DIR}/sdbus_sdio_response_code.h)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/sdbus_adma2_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/sd/request.c
    FUNCTIONS SdBusAdma2EncodeLength SdBusAdma2SetDescriptor SdBusAdma2MarkEnd SdBusAdma2AddressReachable
              SdBusAdma2BoundaryCapacity SdBusBuildAdma2TableFromDmaMapping)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/sdbus_attach_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/sd/hardware.c
    FUNCTIONS SdBusHardwareAttach)
add_executable(sdbus_adma2_tegra t_adma2_tegra.c ${CMAKE_CURRENT_BINARY_DIR}/sdbus_adma2_code.h
               ${CMAKE_CURRENT_BINARY_DIR}/sdbus_attach_code.h)
target_compile_options(sdbus_adma2_tegra PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(sdbus_adma2_tegra PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/sdk/include)
add_test(NAME sdbus.adma2_tegra COMMAND sdbus_adma2_tegra)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/sdbus_amd_emmc_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/sd/hardware.c
    FUNCTIONS SdBusAmdEmmcGetSlotCapabilities SdBusStringContainsId SdBusStringEqualsId SdBusMultiSzContainsAnyId
              SdBusDevicePropertyContainsAnyId SdBusDeviceMatchesAnyId SdBusDeviceMatchesAnyExactId
              SdBusHardwareGetSlotCapabilities SdBusHardwareAttachOps SdBusHardwareAttach
    BLOCKS "static const SDBUS_HARDWARE_OPS SdBusAmdEmmcOps" "};")
add_executable(sdbus_amd_emmc t_amd_emmc.c ${CMAKE_CURRENT_BINARY_DIR}/sdbus_amd_emmc_code.h)
target_compile_options(sdbus_amd_emmc PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(sdbus_amd_emmc PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/sdk/include)
add_test(NAME sdbus.amd_emmc COMMAND sdbus_amd_emmc)
