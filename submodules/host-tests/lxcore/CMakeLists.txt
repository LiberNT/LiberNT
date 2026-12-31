# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Linux subsystem device list tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME lxcore.pci_functions SOURCE t_pci_functions.c COMPONENT lxcore)
host_c_test(NAME lxcore.sync SOURCE t_sync.c COMPONENT lxcore)
host_c_test(NAME lxcore.interop SOURCE t_interop.c COMPONENT lxcore)
