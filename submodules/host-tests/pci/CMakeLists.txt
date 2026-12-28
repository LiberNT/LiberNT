host_c_test(NAME pci.registry_type SOURCE t_registry_type.c COMPONENT pci)
host_c_test(NAME pci.pdo_properties SOURCE t_pdo_properties.c COMPONENT pci)
host_c_test(NAME pci.platform_wake SOURCE t_platform_wake.c COMPONENT pci)

# pci.pdo_power_restart compiles the power-sequencing translation unit against
# a kernel shim and drives the restart-time wake against an emulated PCI
# configuration space whose D-state transitions complete asynchronously.
add_executable(pci_pdo_power_restart t_pdo_power_restart.c)
target_include_directories(pci_pdo_power_restart PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/pdopwshim
    ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/pci)
target_compile_options(pci_pdo_power_restart PRIVATE -fms-extensions -fshort-wchar -fgnu89-inline -w)
add_test(NAME pci.pdo_power_restart COMMAND pci_pdo_power_restart)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_msix_translate_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/pci/pdo.c
    FUNCTIONS PciPdoGetMsixTableAddress)
add_executable(pci_msix_translate t_msix_translate.c ${CMAKE_CURRENT_BINARY_DIR}/pci_msix_translate_code.h)
target_compile_options(pci_msix_translate PRIVATE -std=gnu11 -g -Wall -Wextra -Werror)
target_include_directories(pci_msix_translate PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME pci.msix_translate COMMAND pci_msix_translate)
