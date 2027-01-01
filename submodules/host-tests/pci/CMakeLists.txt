host_c_test(NAME pci.registry_type SOURCE t_registry_type.c COMPONENT pci)
host_c_test(NAME pci.pdo_properties SOURCE t_pdo_properties.c COMPONENT pci)
host_c_test(NAME pci.pdo_bar_display SOURCE t_pdo_bar_display.c COMPONENT pci)
host_c_test(NAME pci.platform_wake SOURCE t_platform_wake.c COMPONENT pci)

# pci.pdo_power_restart compiles the power-sequencing translation unit and drives the restart-time wake against an emulated PCI
# configuration space whose D-state transitions complete asynchronously.
host_c_test(NAME pci.pdo_power_restart SOURCE t_pdo_power_restart.c COMPONENT pci)
