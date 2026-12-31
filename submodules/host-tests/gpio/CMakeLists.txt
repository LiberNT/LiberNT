# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     GPIO controller driver and GpioClx host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME gpio.tegragpio_acpi_resources SOURCE t_tegragpio_acpi_resources.c COMPONENT ufx01000)
host_c_test(NAME gpio.gpioclx_region SOURCE t_gpioclx_region.c COMPONENT msgpioclx)
host_c_test(NAME gpio.acpi_gpio_region SOURCE t_acpi_gpio_region.c COMPONENT acpi DEFINES ACPI_USE_SYSTEM_INTTYPES)
host_c_test(NAME gpio.acpi_gpio_dependency SOURCE t_acpi_gpio_dependency.c COMPONENT acpi DEFINES ACPI_USE_SYSTEM_INTTYPES)
