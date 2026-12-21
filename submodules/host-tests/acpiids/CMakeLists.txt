# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     ACPI compatible identifier host regression test
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/id.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/bus/acpi.c FUNCTIONS LbpId)
add_executable(acpi_compatible_ids t_ids.c ${CMAKE_CURRENT_BINARY_DIR}/id.h)
target_include_directories(acpi_compatible_ids PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${HOSTWDK_DIR}/include
    ${REACTOS_HOST_SOURCE_ROOT}/ntos/bus)
target_compile_options(acpi_compatible_ids PRIVATE -Wall -Wextra)
add_test(NAME acpi.compatible_ids COMMAND acpi_compatible_ids)
