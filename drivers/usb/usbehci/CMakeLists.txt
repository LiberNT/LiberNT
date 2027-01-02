
list(APPEND SOURCE
    driver.c
    events.c
    frames.c
    host.c
    job.c
    pipe.c
    ports.c
    ring.c
    ehci.h)

add_library(usbehci MODULE
    ${SOURCE}
    usbehci.rc)

set_module_type(usbehci kernelmodedriver)
add_importlibs(usbehci usbport usbd hal ntoskrnl)
add_pch(usbehci ehci.h SOURCE)
add_cd_file(TARGET usbehci DESTINATION libernt/system32/drivers NO_CAB FOR all)
