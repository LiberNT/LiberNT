# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     DMA remapping against an emulated unit
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME iommu.amdvi_domain SOURCE t_amdvi_domain.c COMPONENT ntoskrnl SOURCES amdvi_unit.c TIMEOUT 30)
host_c_test(NAME iommu.vtd_wake SOURCE t_vtd_wake.c COMPONENT ntoskrnl TIMEOUT 30)
