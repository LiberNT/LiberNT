
list(APPEND INF_FILES
    battery.inf
    bda.inf
    bth.inf
    c_extension.inf
    c_firmware.inf
    c_image.inf
    c_media.inf
    c_smartcardreader.inf
    c_swcomponent.inf
    c_wpd.inf
    display.inf
    fdc.inf
    cpu.inf
    hal.inf
    hdc.inf
    input.inf
    keyboard.inf
    ks.inf
    kscaptur.inf
    legcydrv.inf
    lntuvc.inf
    machine.inf
    monitor.inf
    msmouse.inf
    msports.inf
    ndisuio.inf
    NET_NIC.inf
    nettcpip.inf
    scsi.inf
    shortcuts.inf
    umpass.inf
    unknown.inf
    usbaudio2.inf
    usb.inf
    wdma_usb.inf
    usbport.inf
    volume.inf
    wdmaudio.inf
    wmiacpi.inf
    wpdmtp.inf)

if(REACTOS_USE_XPDM)
    list(APPEND INF_FILES display_xpdm.inf)
endif()

list(APPEND UTF8_INF_FILES
    defltwk.inf
    font.inf
    intl.inf
    layout.inf)

# module name is used for a custom target creation, so we can put any unique name here
add_driver_inf(media_inf ${INF_FILES})

foreach(item ${UTF8_INF_FILES})
    add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/${item}" DESTINATION reactos/inf FOR all)
endforeach(item)

add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/syssetup.inf DESTINATION reactos/inf FOR all)
