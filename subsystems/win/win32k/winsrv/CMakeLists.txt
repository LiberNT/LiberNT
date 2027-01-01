
include_directories(${LIBERNT_SOURCE_DIR}/sdk/include/libernt/subsys)

spec2def(winsrv.dll winsrv.spec)

add_library(winsrv MODULE
    blockscreen.c
    harderror.c
    main.c
    shutdown.c
    winsrv.rc
    ${CMAKE_CURRENT_BINARY_DIR}/winsrv.def)

set_module_type(winsrv win32dll UNICODE ENTRYPOINT DllMain 12)
add_delay_importlibs(winsrv gdi32 user32)
add_importlibs(winsrv basesrv csrsrv win32u kernel32 ntdll)
add_dependencies(winsrv psdk)
add_cd_file(TARGET winsrv DESTINATION libernt/system32 FOR all)
