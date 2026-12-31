
spec2def(pciidex.sys pciidex.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    chipset/ahci_generic.c
    chipset/ahci_hw.c
    chipset/ahci_io.c
    chipset/amd.c
    chipset/ati.c
    chipset/cmd.c
    chipset/intel.c
    chipset/pata_channel.c
    chipset/pata_controller.c
    chipset/pata_hw.c
    chipset/pata_io.c
    chipset/pata_mode.c
    chipset/pata_timing.c
    chipset/pctech.c
    chipset/sil680.c
    chipset/svw_pata.c
    chipset/svw_sata.c
    chipset/toshiba.c
    chipset/via.c
    acpi.c
    ahci.h
    atachan.h
    atactrl.h
    chanops.c
    channel.c
    channelid.c
    channelif.c
    channelres.c
    channels.h
    children.c
    controller.c
    controllerpci.c
    debug.h
    miniport.c
    pciidex.c
    pciidex.h
    power.c)

# PowerPC PReP machines also wire PATA channels to ISA legacy ports.
if(ARCH STREQUAL "i386" OR ARCH STREQUAL "ppc")
    add_definitions(-DATA_DETECT_LEGACY_DEVICES)
    list(APPEND SOURCE chipset/pata_legacy.c)
endif()

add_library(pciidex MODULE
    ${SOURCE}
    pciidex.rc
    ${CMAKE_CURRENT_BINARY_DIR}/pciidex.def)

add_pch(pciidex pciidex.h SOURCE)
set_module_type(pciidex kernelmodedriver)
add_importlibs(pciidex ntoskrnl hal)
add_cd_file(TARGET pciidex DESTINATION libernt/system32/drivers NO_CAB FOR all)
