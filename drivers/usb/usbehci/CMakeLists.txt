
list(APPEND SOURCE
    companion.c
    endpoint.c
    interrupt.c
    miniport.c
    power.c
    queue.c
    roothub.c
    schedule.c
    start.c
    usbehci.h)

add_library(usbehci MODULE
    ${SOURCE}
    guid.c
    usbehci.rc)

set_module_type(usbehci kernelmodedriver)
add_importlibs(usbehci usbport usbd hal ntoskrnl)
add_pch(usbehci usbehci.h SOURCE)
add_cd_file(TARGET usbehci DESTINATION libernt/system32/drivers NO_CAB FOR all)
