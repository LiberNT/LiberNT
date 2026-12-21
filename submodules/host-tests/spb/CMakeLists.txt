# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     SPB controller driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(TEGRAI2C_SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/base/tegrai2c/tegrai2c.c)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/tegrai2c_packet_defines.h SOURCE ${TEGRAI2C_SOURCE}
    BLOCKS "#define TEGRAI2C_SIZE" "#define TEGRAI2C_ACPI_I2C_LENGTH")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/tegrai2c_packet_types.h SOURCE ${TEGRAI2C_SOURCE}
    BLOCKS "typedef struct _TEGRAI2C_PERIPHERAL" "} TEGRAI2C, *PTEGRAI2C;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/tegrai2c_packet_code.h SOURCE ${TEGRAI2C_SOURCE}
    FUNCTIONS TegraI2cIctlrSource TegraI2cPeripheralOf TegraI2cClockSource TegraI2cSetSpeed TegraI2cResetController
              TegraI2cError TegraI2cCursorNext TegraI2cNextWord TegraI2cPump TegraI2cWantedInterrupts
              TegraI2cStartPacket TegraI2cStartTransfer TegraI2cFinish TegraI2cService TegraI2cExpire
              TegraI2cMaskInterrupt TegraI2cAdvance TegraI2cDeferred TegraI2cRunSequence)
add_executable(spb_tegrai2c_packet t_tegrai2c_packet.c ${CMAKE_CURRENT_BINARY_DIR}/tegrai2c_packet_defines.h
    ${CMAKE_CURRENT_BINARY_DIR}/tegrai2c_packet_types.h ${CMAKE_CURRENT_BINARY_DIR}/tegrai2c_packet_code.h)
target_compile_options(spb_tegrai2c_packet PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(spb_tegrai2c_packet PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME spb.tegrai2c_packet COMMAND spb_tegrai2c_packet)

host_c_test(NAME spb.acpi_gsb_region SOURCE t_acpi_gsb_region.c COMPONENT acpi DEFINES ACPI_USE_SYSTEM_INTTYPES)
host_c_test(NAME spb.lsspi SOURCE t_lsspi.c)
host_c_test(NAME spb.lsspi_pci SOURCE t_lsspi_pci.c
    INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/wdf/kmdf/1.17)
host_c_test(NAME spb.lsi2c SOURCE t_lsi2c.c)
