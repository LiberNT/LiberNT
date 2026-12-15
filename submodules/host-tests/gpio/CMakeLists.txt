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
