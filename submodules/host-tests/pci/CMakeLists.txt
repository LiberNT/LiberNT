host_extract(${CMAKE_CURRENT_BINARY_DIR}/scope.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/bus/eval.c
    FUNCTIONS LbpBindFunction LbpUnbindFunction LbpPciScope)
add_executable(pci_acpi_scope t_scope.c ${CMAKE_CURRENT_BINARY_DIR}/scope.h)
target_include_directories(pci_acpi_scope PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${HOSTWDK_DIR}/include
    ${REACTOS_HOST_SOURCE_ROOT}/ntos/bus)
add_test(NAME pci.acpi_scope COMMAND pci_acpi_scope)
