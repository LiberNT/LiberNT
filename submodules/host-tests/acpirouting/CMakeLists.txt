# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     ACPI PCI interrupt routing host regression test
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

add_executable(acpi_pci_routing test.c
    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/acpi/busmgr/acpi_pci_routing.c)
target_include_directories(acpi_pci_routing BEFORE PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/acpi/acpica/include)
target_compile_options(acpi_pci_routing PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-multichar)
add_test(NAME acpi.pci_bridge_prt COMMAND acpi_pci_routing)

add_executable(acpi_pci_link_resume t_link_resume.c
    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/acpi/busmgr/acpi_pci_routing.c)
target_include_directories(acpi_pci_link_resume BEFORE PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/acpi/acpica/include)
target_compile_options(acpi_pci_link_resume PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-multichar)
add_test(NAME acpi.pci_link_resume COMMAND acpi_pci_link_resume)

host_c_test(NAME acpi.debugger_path_type SOURCE t_debugger_path_type.c COMPONENT acpi DEFINES ACPI_USE_SYSTEM_INTTYPES)
host_c_test(NAME acpi.tpm2_power SOURCE t_debugger_path_type.c COMPONENT acpi DEFINES TEST_TPM2_POWER)
host_c_test(NAME acpi.pci_wake_state SOURCE t_pci_wake_state.c COMPONENT acpi DEFINES ACPI_USE_SYSTEM_INTTYPES)
host_c_test(NAME acpi.intelpmc_power SOURCE t_pci_wake_state.c COMPONENT acpi DEFINES TEST_INTELPMC_POWER)

set(notify "${CMAKE_CURRENT_BINARY_DIR}/thermal_notify.h")
host_extract("${notify}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/acpi/thermal.c"
    FUNCTIONS AcpiThermalNotify)
add_executable(acpi_thermal_notify t_thermal_notify.c "${notify}")
target_include_directories(acpi_thermal_notify PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(acpi_thermal_notify PRIVATE -Wall -Wextra -Werror)
add_test(NAME acpi.thermal_notify COMMAND acpi_thermal_notify)
host_c_test(NAME acpi.intelocwdt_power SOURCE t_thermal_notify.c COMPONENT acpi DEFINES TEST_INTELOCWDT_POWER)
