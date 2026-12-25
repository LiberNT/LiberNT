# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     HAL interrupt line shape host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME halgsi.device_shape SOURCE t_device_shape.c COMPONENT lib_hal_generic)
host_c_test(NAME halgsi.pci_bus_limit SOURCE t_pci_bus_limit.c COMPONENT lib_hal_acpi)
