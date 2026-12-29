# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     GPIO controller driver and GpioClx host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/tegragpio_acpi_resources.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/base/tegragpio/tegragpio.c
    BLOCKS "#define TEGRAGPIO_BANKS" "} TEGRAGPIO_CONTEXT" FUNCTIONS TegraGpioPrepareController)
add_executable(gpio_tegragpio_acpi_resources t_tegragpio_acpi_resources.c ${CMAKE_CURRENT_BINARY_DIR}/tegragpio_acpi_resources.h)
target_compile_options(gpio_tegragpio_acpi_resources PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(gpio_tegragpio_acpi_resources PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME gpio.tegragpio_acpi_resources COMMAND gpio_tegragpio_acpi_resources)

set(OPREGION ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/acpi/opregion.c)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/acpi_gpio_region_helpers.h SOURCE ${OPREGION}
    FUNCTIONS AcpiOpRegionNtStatusToAcpiStatus AcpiOpRegionAcpiStatusToNtStatus AcpiOpRegionGetDeviceData)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/acpi_gpio_region.h SOURCE ${OPREGION} FROM "#define ACPI_GPIO_REGION_TAG")
add_executable(gpio_acpi_gpio_region t_acpi_gpio_region.c
    ${CMAKE_CURRENT_BINARY_DIR}/acpi_gpio_region_helpers.h ${CMAKE_CURRENT_BINARY_DIR}/acpi_gpio_region.h)
target_compile_options(gpio_acpi_gpio_region PRIVATE -std=gnu11 -g -Wall -Wno-unused-function -Wno-unused-variable)
target_include_directories(gpio_acpi_gpio_region PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME gpio.acpi_gpio_region COMMAND gpio_acpi_gpio_region)

set(GPIOCLX ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/drivers/wdf/cx/gpioclx.c)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/gpioclx_region_defines.h SOURCE ${GPIOCLX}
    BLOCKS "#define GPIOCLX_ACPI_GPIO_TAG" "#define GPIOCLX_ACPI_INT_POLARITY_BOTH")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/gpioclx_region_file.h SOURCE ${GPIOCLX}
    BLOCKS "typedef struct _GPIOCLX_FILE_CONTEXT" "} GPIOCLX_FILE_CONTEXT")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/gpioclx_region_descriptor.h SOURCE ${GPIOCLX}
    BLOCKS "typedef struct _GPIOCLX_ACPI_GPIO_DESCRIPTOR" "} GPIOCLX_ACPI_GPIO_DESCRIPTOR")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/gpioclx_region_connection.h SOURCE ${GPIOCLX}
    BLOCKS "typedef struct _GPIOCLX_REGION_CONNECTION" "} GPIOCLX_REGION_CONNECTION")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/gpioclx_region_code.h SOURCE ${GPIOCLX}
    FUNCTIONS GpioCxParseDescriptor GpioCxConnectPins GpioCxDisconnectPins GpioCxReadPinTable GpioCxWritePinTable
              GpioCxReadPins GpioCxWritePins
              GpioCxFindRegionConnection GpioCxRegionAccess GpioCxConnectRegion GpioCxDisconnectRegion)
add_executable(gpio_gpioclx_region t_gpioclx_region.c
    ${CMAKE_CURRENT_BINARY_DIR}/gpioclx_region_defines.h ${CMAKE_CURRENT_BINARY_DIR}/gpioclx_region_file.h
    ${CMAKE_CURRENT_BINARY_DIR}/gpioclx_region_descriptor.h ${CMAKE_CURRENT_BINARY_DIR}/gpioclx_region_connection.h
    ${CMAKE_CURRENT_BINARY_DIR}/gpioclx_region_code.h)
target_compile_options(gpio_gpioclx_region PRIVATE -std=gnu11 -g -Wall -Wno-unused-function -Wno-unused-variable -Wno-unknown-pragmas)
target_include_directories(gpio_gpioclx_region PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME gpio.gpioclx_region COMMAND gpio_gpioclx_region)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/acpi_gpio_dependency.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/acpi/buspdo.c
    FUNCTIONS BuspFindAcpiPdoByHandle BuspIsDependencyReady BuspAreDependenciesReady)
add_executable(gpio_acpi_gpio_dependency t_acpi_gpio_dependency.c ${CMAKE_CURRENT_BINARY_DIR}/acpi_gpio_dependency.h)
target_compile_options(gpio_acpi_gpio_dependency PRIVATE -std=gnu11 -g -Wall -Wno-unused-function -Wno-unused-variable)
target_include_directories(gpio_acpi_gpio_dependency PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME gpio.acpi_gpio_dependency COMMAND gpio_acpi_gpio_dependency)
