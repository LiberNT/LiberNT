spec2def(ippmon.dll ippmon.spec)

add_library(ippmon MODULE
    config.c
    ipp.c
    main.c
    ports.c
    xcv.c
    ippmon.rc
    ${CMAKE_CURRENT_BINARY_DIR}/ippmon.def)

set_module_type(ippmon win32dll UNICODE)
target_link_libraries(ippmon wine)
add_importlibs(ippmon advapi32 spoolss winhttp msvcrt kernel32 ntdll)
add_pch(ippmon precomp.h SOURCE)
add_cd_file(TARGET ippmon DESTINATION reactos/system32 FOR all)
