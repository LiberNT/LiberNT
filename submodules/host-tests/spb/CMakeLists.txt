# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     SPB controller driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME spb.tegrai2c_packet SOURCE t_tegrai2c_packet.c COMPONENT spbcx)
host_c_test(NAME spb.acpi_gsb_region SOURCE t_acpi_gsb_region.c COMPONENT acpi DEFINES ACPI_USE_SYSTEM_INTTYPES)
host_c_test(NAME spb.lsspi SOURCE t_lsspi.c)
host_c_test(NAME spb.lsspi_pci SOURCE t_lsspi_pci.c
    INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/wdf/kmdf/1.17)
host_c_test(NAME spb.lsi2c SOURCE t_lsi2c.c)
