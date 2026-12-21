# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     ACPI PCI interrupt routing host regression test
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

set(BUS_DIR ${REACTOS_HOST_SOURCE_ROOT}/ntos/bus)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/routing.h SOURCE ${BUS_DIR}/acpi.c
    FUNCTIONS LbpValue LbpLittle LbpDescriptor LbpInterrupt LbpLink LbpRootRoutes LbpRoute)
add_executable(acpi_pci_routing t_routes.c ${CMAKE_CURRENT_BINARY_DIR}/routing.h ${BUS_DIR}/aml.c)
target_include_directories(acpi_pci_routing PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${HOSTWDK_DIR}/include ${BUS_DIR})
target_compile_options(acpi_pci_routing PRIVATE -Wall -Wextra)
add_test(NAME acpi.pci_routing COMMAND acpi_pci_routing)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/hal_config.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/hal/pciconfig.h
    FUNCTIONS PciHalReadConfig PciHalWriteConfig)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_region.h SOURCE ${BUS_DIR}/eval.c FUNCTIONS LbpRegionPci)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_ids.h SOURCE ${BUS_DIR}/pciids.c
    BLOCKS "#define PCI_CAPABILITY_WALK_LIMIT" "#define PCI_CAPABILITY_WALK_LIMIT"
    FUNCTIONS PciIdsReadConfig PciIdsBridgeSubsystem)
add_executable(acpi_pci_config t_pci_config.c ${BUS_DIR}/aml.c ${CMAKE_CURRENT_BINARY_DIR}/hal_config.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_region.h ${CMAKE_CURRENT_BINARY_DIR}/pci_ids.h)
target_include_directories(acpi_pci_config PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${HOSTWDK_DIR}/include ${BUS_DIR})
target_compile_options(acpi_pci_config PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME acpi.pci_config COMMAND acpi_pci_config)

add_executable(acpi_aml t_aml.c ${REACTOS_HOST_SOURCE_ROOT}/ntos/bus/aml.c)
target_include_directories(acpi_aml PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/ntos/bus)
target_compile_options(acpi_aml PRIVATE -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(acpi_aml PRIVATE -fsanitize=address,undefined)
add_test(NAME acpi.aml COMMAND acpi_aml)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/bus_dma.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/bus/bus.c
    FUNCTIONS LbpDma)
add_executable(acpi_bus_dma t_dma.c ${CMAKE_CURRENT_BINARY_DIR}/bus_dma.h)
target_include_directories(acpi_bus_dma PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME acpi.bus_dma COMMAND acpi_bus_dma)

# Standalone host builds have no PE images to inspect.
if(REACTOS_BINARY_DIR AND EXISTS "${REACTOS_BINARY_DIR}/build.ninja")
    find_program(ACPI_OBJDUMP llvm-objdump)
    find_program(ACPI_PYTHON python3)
    if(ACPI_OBJDUMP AND ACPI_PYTHON)
        add_test(NAME acpi.bus_shims COMMAND ${ACPI_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/check_shims.py
            ${REACTOS_BINARY_DIR} ${ACPI_OBJDUMP} ${CMAKE_MAKE_PROGRAM})
        set_tests_properties(acpi.bus_shims PROPERTIES REQUIRED_FILES
            "${REACTOS_BINARY_DIR}/ntos/ntoskrnl.exe;${REACTOS_BINARY_DIR}/drivers/bus/pci/pci.sys;${REACTOS_BINARY_DIR}/drivers/bus/acpi/acpi.sys")
    endif()
endif()

host_extract(${CMAKE_CURRENT_BINARY_DIR}/bus_pci.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/bus/pci.c
    FUNCTIONS LbpConfig LbpProbeBar LbpPciResources)
add_executable(acpi_bus_resources t_resources.c ${CMAKE_CURRENT_BINARY_DIR}/bus_pci.h)
target_include_directories(acpi_bus_resources PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME acpi.bus_resources COMMAND acpi_bus_resources)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/bus_relations.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/bus/bus.c
    FUNCTIONS LbpRelations)
add_executable(acpi_bus_relations t_relations.c ${CMAKE_CURRENT_BINARY_DIR}/bus_relations.h)
target_include_directories(acpi_bus_relations PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME acpi.bus_relations COMMAND acpi_bus_relations)
