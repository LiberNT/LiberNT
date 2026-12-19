# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     ACPI compatible identifier host regression test
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(acpi_compatible_ids test.c
    ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/acpi/compatid.c
    ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/acpi/vendorids.c)
target_include_directories(acpi_compatible_ids BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(acpi_compatible_ids PRIVATE -Wall -Wextra)
add_test(NAME acpi.compatible_ids COMMAND acpi_compatible_ids)
