host_c_test(NAME pci.registry_type SOURCE t_registry_type.c COMPONENT pci)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_platform_power_pdo.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/pci/pdo.c
    FUNCTIONS PdoPlatformPowerDown PdoPlatformPowerUp PdoEnterD0 PdoPlatformPowerDownWorker? PdoPlatformPowerUpWorker PdoAdjustHibernationPath PdoPowerControl)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_platform_power_fdo.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/pci/fdo.c
    FUNCTIONS FdoCreatePdo)
add_executable(pci_platform_power t_platform_power.c ${CMAKE_CURRENT_BINARY_DIR}/pci_platform_power_pdo.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_platform_power_fdo.h)
target_compile_options(pci_platform_power PRIVATE -std=gnu11 -w -Werror=implicit-function-declaration
    -ftrivial-auto-var-init=pattern)
target_include_directories(pci_platform_power PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME pci.platform_power COMMAND pci_platform_power)
