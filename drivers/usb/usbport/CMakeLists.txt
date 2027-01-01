
spec2def(usbport.sys usbport.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    abort.c
    async.c
    bandwidth.c
    bos.c
    bounce.c
    buffer.c
    companion.c
    complete.c
    config.c
    connect.c
    devhandle.c
    dispatch.c
    done.c
    dump.c
    eplife.c
    epstate.c
    epworker.c
    hcinfo.c
    hcstart.c
    idle.c
    iface.c
    interrupt.c
    ioctl.c
    irpqueue.c
    iso.c
    fdostart.c
    map.c
    miniport.c
    names.c
    newdevice.c
    pipe.c
    piperequest.c
    pnp.c
    portattr.c
    power.c
    queue.c
    resources.c
    restore.c
    rhpdo.c
    rhrequest.c
    rhstatus.c
    roothub.c
    services.c
    setup.c
    split.c
    streams.c
    timer.c
    transfer.c
    transport.c
    tt.c
    ttclear.c
    urb.c
    usb2.c
    userreq.c
    waitwake.c
    worker.c)

list(APPEND PCH_SKIP_SOURCE
    guid.c)

add_library(usbport MODULE
    ${SOURCE}
    ${PCH_SKIP_SOURCE}
    usbport.rc
    ${CMAKE_CURRENT_BINARY_DIR}/usbport.def)

add_pch(usbport usbport.h "${PCH_SKIP_SOURCE}")
set_module_type(usbport kernelmodedriver)
target_link_libraries(usbport ${PSEH_LIB})
add_importlibs(usbport ntoskrnl hal)
add_cd_file(TARGET usbport DESTINATION libernt/system32/drivers NO_CAB FOR all)
