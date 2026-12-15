# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     ACPI PCI interrupt routing host regression test
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

add_executable(acpi_pci_routing test.c
    ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/acpi/busmgr/acpi_pci_routing.c)
target_include_directories(acpi_pci_routing BEFORE PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/acpi/acpica/include)
target_compile_options(acpi_pci_routing PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-multichar)
add_test(NAME acpi.pci_bridge_prt COMMAND acpi_pci_routing)

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME acpi.system_memory_register COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/acpi-system-memory-register-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME acpi.pci_memory_window COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/pci-memory-window-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
endif()
