# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     IDE controller driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(PCIIDEX ${LIBERNT_HOST_SOURCE_ROOT}/drivers/storage/ide/pciidex)

host_c_test(NAME pciidex.set_transfer_mode SOURCE t_set_transfer_mode.c COMPONENT pciidex)
host_c_test(NAME pciidex.ahci_polling_detach SOURCE t_ahci_polling_detach.c COMPONENT pciidex
    SOURCES ${PCIIDEX}/fdo.c ${PCIIDEX}/chipset/ahci_hw.c LIBS pthread TIMEOUT 20)
host_c_test(NAME pciidex.pata_polling_abort SOURCE t_pata_polling_abort.c COMPONENT pciidex
    SOURCES ${PCIIDEX}/fdo.c ${PCIIDEX}/chipset/ahci_hw.c)
host_c_test(NAME pciidex.bus_interface SOURCE t_bus_interface.c COMPONENT pciidex
    SOURCES ${PCIIDEX}/fdo.c ${PCIIDEX}/pdo.c)
host_c_test(NAME pciidex.ahci_requests SOURCE t_ahci_requests.c COMPONENT pciidex SOURCES ${PCIIDEX}/chipset/ahci_io.c)
host_c_test(NAME pciidex.dma_start_once SOURCE t_dma_start_once.c COMPONENT pciidex)
