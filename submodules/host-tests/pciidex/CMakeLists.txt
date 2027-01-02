# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     IDE controller driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(PCIIDEX ${LIBERNT_HOST_SOURCE_ROOT}/drivers/storage/ide/pciidex)

host_c_test(NAME pciidex.set_transfer_mode SOURCE t_set_transfer_mode.c COMPONENT pciidex)
host_c_test(NAME pciidex.ahci_polling_detach SOURCE t_ahci_polling_detach.c COMPONENT pciidex
    SOURCES ${PCIIDEX}/chanops.c ${PCIIDEX}/chipset/ahci_hw.c LIBS pthread TIMEOUT 20)
host_c_test(NAME pciidex.pata_polling_abort SOURCE t_pata_polling_abort.c COMPONENT pciidex
    SOURCES ${PCIIDEX}/chanops.c ${PCIIDEX}/chipset/ahci_hw.c)
host_c_test(NAME pciidex.bus_interface SOURCE t_bus_interface.c COMPONENT pciidex
    SOURCES ${PCIIDEX}/controller.c ${PCIIDEX}/controllerpci.c ${PCIIDEX}/children.c ${PCIIDEX}/channel.c)
host_c_test(NAME pciidex.ahci_requests SOURCE t_ahci_requests.c COMPONENT pciidex SOURCES ${PCIIDEX}/chipset/ahci_io.c)

# The whole driver, without the detection of controllers that no bus reports
set(PCIIDEX_DRIVER ${PCIIDEX}/acpi.c ${PCIIDEX}/miniport.c ${PCIIDEX}/pciidex.c ${PCIIDEX}/power.c
    ${PCIIDEX}/chanops.c ${PCIIDEX}/channel.c ${PCIIDEX}/channelid.c ${PCIIDEX}/channelif.c ${PCIIDEX}/channelres.c
    ${PCIIDEX}/children.c ${PCIIDEX}/controller.c ${PCIIDEX}/controllerpci.c
    ${PCIIDEX}/chipset/ahci_generic.c ${PCIIDEX}/chipset/ahci_hw.c ${PCIIDEX}/chipset/ahci_io.c
    ${PCIIDEX}/chipset/amd.c ${PCIIDEX}/chipset/ati.c ${PCIIDEX}/chipset/cmd.c ${PCIIDEX}/chipset/intel.c
    ${PCIIDEX}/chipset/pata_channel.c ${PCIIDEX}/chipset/pata_controller.c ${PCIIDEX}/chipset/pata_hw.c
    ${PCIIDEX}/chipset/pata_io.c ${PCIIDEX}/chipset/pata_mode.c ${PCIIDEX}/chipset/pata_timing.c
    ${PCIIDEX}/chipset/pctech.c ${PCIIDEX}/chipset/sil680.c
    ${PCIIDEX}/chipset/svw_pata.c ${PCIIDEX}/chipset/svw_sata.c ${PCIIDEX}/chipset/toshiba.c ${PCIIDEX}/chipset/via.c)
host_c_test(NAME pciidex.channel_lifecycle SOURCE t_channel_lifecycle.c COMPONENT pciidex SOURCES ${PCIIDEX_DRIVER}
    OPTIONS -fsanitize=address LIBS -fsanitize=address)
host_c_test(NAME pciidex.channel_identity SOURCE t_channel_identity.c COMPONENT pciidex SOURCES ${PCIIDEX_DRIVER}
    OPTIONS -fsanitize=address LIBS -fsanitize=address)
host_c_test(NAME pciidex.transfer_modes SOURCE t_transfer_modes.c COMPONENT pciidex SOURCES ${PCIIDEX_DRIVER}
    OPTIONS -fsanitize=address LIBS -fsanitize=address)
host_c_test(NAME pciidex.controller_start SOURCE t_controller_start.c COMPONENT pciidex SOURCES ${PCIIDEX_DRIVER}
    OPTIONS -fsanitize=address LIBS -fsanitize=address)
host_c_test(NAME pciidex.dma_start_once SOURCE t_dma_start_once.c COMPONENT pciidex)
