# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     GPIO controller driver and GpioClx host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME gpio.tegragpio_acpi_resources SOURCE t_tegragpio_acpi_resources.c COMPONENT ufx01000)
host_c_test(NAME gpio.gpioclx_region SOURCE t_gpioclx_region.c COMPONENT msgpioclx)

set(GPIOCLX ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/drivers/wdf/cx/gpioclx.c)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/gpioclx_region_defines.h SOURCE ${GPIOCLX}
    BLOCKS "#define GPIOCLX_ACPI_GPIO_TAG" "#define GPIOCLX_ACPI_INT_POLARITY_BOTH")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/gpioclx_events.h SOURCE ${GPIOCLX}
    FUNCTIONS GpioCxLowestPin GpioCxEventParameters GpioCxServiceBank GpioCxEvtInterruptIsr
              GpioCxEvtInterruptWorkItem GpioCxEnableEvents GpioCxDisableEvents
              GpioCxEvtPreD0EntryPostHardwareEnabled GpioCxEvtPreD0ExitPreHardwareDisabled)
add_executable(gpio_gpioclx_events t_gpioclx_events.c
    ${CMAKE_CURRENT_BINARY_DIR}/gpioclx_region_defines.h ${CMAKE_CURRENT_BINARY_DIR}/gpioclx_events.h)
target_include_directories(gpio_gpioclx_events PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${HOSTWDK_DIR}/include
    ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include)
target_compile_options(gpio_gpioclx_events PRIVATE -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(gpio_gpioclx_events PRIVATE -fsanitize=address,undefined)
add_test(NAME gpio.gpioclx_events COMMAND gpio_gpioclx_events)
