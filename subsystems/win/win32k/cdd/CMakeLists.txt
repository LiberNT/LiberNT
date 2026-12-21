
list(APPEND SOURCE
    enable.c
    dxgkcdd.c
    escape.c
    pointer.c
    present.c
    redirection.c
    screen.c
    surface.c
    cdd.h)

add_library(cdd MODULE
    ${SOURCE}
    cdd.rc)

set_module_type(cdd kerneldll ENTRYPOINT DriverEntry 8)
add_pch(cdd cdd.h SOURCE)
target_link_libraries(cdd wdmsec libcntpr)
add_importlibs(cdd win32k ntoskrnl hal)
add_dependencies(cdd psdk)
add_cd_file(TARGET cdd DESTINATION reactos/system32 FOR all)
