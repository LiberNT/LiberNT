host_c_test(NAME pci.registry_type SOURCE t_registry_type.c COMPONENT pci)
host_c_test(NAME pci.msi_window SOURCE t_msi_window.c COMPONENT pci)
host_c_test(NAME pci.pcix_utils SOURCE t_pcix_utils.c COMPONENT pcix LIBS pthread TIMEOUT 20)
