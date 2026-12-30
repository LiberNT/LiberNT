# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Serial IO I2C to Resource Hub to I2C-HID chain host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(BUSPDO ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/acpi/buspdo.c)
set(GSBREGION ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/acpi/gsbregion.c)
set(RESHUB ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/reshub/reshub.c)
set(HIDI2C ${LIBERNT_HOST_SOURCE_ROOT}/drivers/hid/hidi2c/hidi2c.c)
set(INTELI2C ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/inteli2c/inteli2c.c)
set(RESHUB_H ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/psdk/reshub.h)
set(RESHUBIO_H ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/drivers/reshubio.h)
set(CMTYPES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/xdk/cmtypes.h)

# The names, sizes and resource constants the chain shares, taken from the headers the drivers include
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i2chid_hub_names.h SOURCE ${RESHUB_H}
    BLOCKS "#define RESOURCE_HUB_DEVICE_NAME " "#define RESOURCE_HUB_PATH_CHARS")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i2chid_hub_ids.h SOURCE ${RESHUBIO_H}
    BLOCKS "#define RH_REGISTER_CONNECTION_VERSION" "#define RH_SECONDARY_INTERRUPT_CONNECTION_ID")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i2chid_cmtypes.h SOURCE ${CMTYPES}
    BLOCKS "#define CmResourceTypeNull" "#define CmResourceTypeConnection"
           "#define CM_RESOURCE_CONNECTION_CLASS_GPIO" "#define CM_RESOURCE_CONNECTION_TYPE_FUNCTION_CONFIG"
           "#define CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE" "#define CM_RESOURCE_INTERRUPT_WAKE_HINT"
           "typedef enum _CM_SHARE_DISPOSITION" "} CM_SHARE_DISPOSITION;")

# t_connection_id: the id ACPI derives is the file name the hub parses back, as HID over I2C builds it
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i2chid_connection_buspdo.h SOURCE ${BUSPDO}
    FUNCTIONS BuspGetConnectionId)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i2chid_connection_gsbregion.h SOURCE ${GSBREGION}
    FUNCTIONS AcpiGsbConnectionId)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i2chid_connection_reshub.h SOURCE ${RESHUB}
    FUNCTIONS RhParseConnectionId)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i2chid_connection_hidi2c.h SOURCE ${HIDI2C}
    FUNCTIONS HidI2cParseResources HidI2cOpenBus)
add_executable(i2chid_connection_id t_connection_id.c
    ${CMAKE_CURRENT_BINARY_DIR}/i2chid_hub_names.h ${CMAKE_CURRENT_BINARY_DIR}/i2chid_hub_ids.h
    ${CMAKE_CURRENT_BINARY_DIR}/i2chid_cmtypes.h ${CMAKE_CURRENT_BINARY_DIR}/i2chid_connection_buspdo.h
    ${CMAKE_CURRENT_BINARY_DIR}/i2chid_connection_gsbregion.h ${CMAKE_CURRENT_BINARY_DIR}/i2chid_connection_reshub.h
    ${CMAKE_CURRENT_BINARY_DIR}/i2chid_connection_hidi2c.h)
target_compile_options(i2chid_connection_id PRIVATE -std=gnu11 -g -Wall -Wno-unused-function -fshort-wchar -fms-extensions)
target_include_directories(i2chid_connection_id PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME i2chid.connection_id COMMAND i2chid_connection_id)

# t_register_connection: the AML property blob, from the ACPI driver through the hub to the GSB region handler.
# buspdo.c and reshub.c are compiled whole, so the blob is the one the shipped drivers write and read; the
# gsbregion helper is the third reader of the same bytes and is extracted verbatim (gsbregion.c:165).
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i2chid_gsb_connection.h SOURCE ${GSBREGION}
    FUNCTIONS AcpiGsbI2cConnectionLength
    BLOCKS "#define ACPI_GSB_REGION_TAG" "#define ACPI_GSB_SERIAL_BUS_MINIMUM_LENGTH")
host_c_test(NAME i2chid.register_connection SOURCE t_register_connection.c COMPONENT acpi
    DEFINES ACPI_USE_SYSTEM_INTTYPES LIBS acpica_hostosl
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/i2chid_gsb_connection.h)

# t_spb_bridge: the connection properties the hub holds turned into an inteli2c transfer request.
# reshub.c is compiled whole; the controller end is a device that records the IOCTL_INTELI2C_* requests, because the
# two modules meet only at those ioctls in inteli2c.h, and what inteli2c does with them is not pinned by any test.
host_c_test(NAME i2chid.spb_bridge SOURCE t_spb_bridge.c)
