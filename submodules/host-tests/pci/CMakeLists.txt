host_c_test(NAME pci.registry_type SOURCE t_registry_type.c COMPONENT pci)
host_c_test(NAME pci.pdo_properties SOURCE t_pdo_properties.c COMPONENT pci)
host_c_test(NAME pci.pdo_bar_display SOURCE t_pdo_bar_display.c COMPONENT pci)
host_c_test(NAME pci.platform_wake SOURCE t_platform_wake.c COMPONENT pci)

# pci.pdo_power_restart compiles the power-sequencing translation unit against
# a kernel shim and drives the restart-time wake against an emulated PCI
# configuration space whose D-state transitions complete asynchronously.
add_executable(pci_pdo_power_restart t_pdo_power_restart.c)
target_include_directories(pci_pdo_power_restart PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/pdopwshim
    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/pci)
target_compile_options(pci_pdo_power_restart PRIVATE -fms-extensions -fshort-wchar -fgnu89-inline -w)
add_test(NAME pci.pdo_power_restart COMMAND pci_pdo_power_restart)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_msix_translate_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/pci/pdo.c
    FUNCTIONS PciPdoGetMsixTableAddress)
add_executable(pci_msix_translate t_msix_translate.c ${CMAKE_CURRENT_BINARY_DIR}/pci_msix_translate_code.h)
target_compile_options(pci_msix_translate PRIVATE -std=gnu11 -g -Wall -Wextra -Werror)
target_include_directories(pci_msix_translate PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME pci.msix_translate COMMAND pci_msix_translate)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_arm64_hal_acpi_types.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/hal/acpi_pci.h
    BLOCKS "typedef struct _HAL_ACPI_PCI_WINDOW" "} HAL_ACPI_PCI_ROOT_INFO,")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_arm64_hal_acpip_types.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/hal/armcommon/include/halacpip.h
    BLOCKS "typedef struct _HALP_ACPI_MCFG_ALLOCATION" "} HALP_ACPI_MCFG_ALLOCATION,"
           "#define HALP_ARM64_MAX_PCI_WINDOWS 8" "} HALP_ARM64_PCI_WINDOW,")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_arm64_hal_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/hal/armcommon/halarm64.c
    BLOCKS "#define HAL_ARM64_MAX_PCI_ROOT_BRIDGES 16" "static ULONG HalpArm64PciRootBridgeCount"
    FUNCTIONS HalpArm64AddPciWindow HalpConfigurePciRootBridge HalpTranslateBusAddress HalTranslateBusAddress)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_arm64_hal_dt_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/hal/armcommon/acpi/halacpi.c
    FUNCTIONS HalpAcpiMcfgFromDeviceTree)
add_executable(pci_msix_translate_arm64_hal
    t_msix_translate_arm64_hal.c
    ${CMAKE_CURRENT_BINARY_DIR}/pci_arm64_hal_acpi_types.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_arm64_hal_acpip_types.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_arm64_hal_code.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_arm64_hal_dt_code.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_msix_translate_code.h)
target_compile_options(pci_msix_translate_arm64_hal PRIVATE -std=gnu11 -g -fno-strict-aliasing -Wall -Wextra -Werror)
target_include_directories(pci_msix_translate_arm64_hal PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME pci.msix_translate_arm64_hal COMMAND pci_msix_translate_arm64_hal)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_bus_interface_translate_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/pci/pdo.c
    FUNCTIONS InterfaceBusTranslateBusAddress)
add_executable(pci_bus_interface_translate_arm64_hal
    t_bus_interface_translate_arm64_hal.c
    ${CMAKE_CURRENT_BINARY_DIR}/pci_arm64_hal_acpi_types.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_arm64_hal_acpip_types.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_arm64_hal_code.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_bus_interface_translate_code.h)
target_compile_options(pci_bus_interface_translate_arm64_hal PRIVATE -std=gnu11 -g -fno-strict-aliasing -Wall -Wextra -Wno-unused-parameter -Werror)
target_include_directories(pci_bus_interface_translate_arm64_hal PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME pci.bus_interface_translate_arm64_hal COMMAND pci_bus_interface_translate_arm64_hal)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_io_bar_reachable_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/pci/pdo.c
    FUNCTIONS PciPdoIoBarReachable)
add_executable(pci_io_bar_reachable
    t_io_bar_reachable.c
    ${CMAKE_CURRENT_BINARY_DIR}/pci_io_bar_reachable_code.h)
target_compile_options(pci_io_bar_reachable PRIVATE -std=gnu11 -g -Wall -Wextra -Werror)
target_include_directories(pci_io_bar_reachable PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME pci.io_bar_reachable COMMAND pci_io_bar_reachable)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_pnp_resource_pdo_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/pci/pdo.c
    FUNCTIONS PciPdoIoBarReachable PciPdoGetSegment PciPdoShouldExposeInterruptResources
              PciPdoSetMemoryRequirement PciPdoInitializeBarRequirement
              PciPdoPreferredBarBase PciPdoAppendBarRequirements
              PdoQueryBusInformation PdoQueryResourceRequirements PdoQueryResources
              InterfaceBusTranslateBusAddress)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_pnp_resource_fdo_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/pci/fdo.c
    FUNCTIONS FdoStartDevice)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_pnp_resource_pci_inline.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/pci/pci.h
    FUNCTIONS PciIsBusInRange)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_pnp_resource_hookhal_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/pci/hookhal.c
    FUNCTIONS PciFindFdoByBusNumber)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_pnp_resource_pnp_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/io/pnpmgr/pnpresource.c
    FUNCTIONS IopSelectAlternativeList IopFixupResourceListWithRequirements IopTranslateResourceList)
add_executable(pci_pnp_resource_translate_arm64_hal
    t_pnp_resource_translate_arm64_hal.c
    ${CMAKE_CURRENT_BINARY_DIR}/pci_arm64_hal_acpi_types.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_arm64_hal_acpip_types.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_arm64_hal_code.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_pnp_resource_pdo_code.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_pnp_resource_fdo_code.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_pnp_resource_pci_inline.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_pnp_resource_hookhal_code.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_pnp_resource_pnp_code.h)
target_compile_options(pci_pnp_resource_translate_arm64_hal PRIVATE -std=gnu11 -g -fno-strict-aliasing -Wall -Wextra -Wno-unused-parameter -Werror)
target_include_directories(pci_pnp_resource_translate_arm64_hal PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME pci.pnp_resource_translate_arm64_hal COMMAND pci_pnp_resource_translate_arm64_hal)
