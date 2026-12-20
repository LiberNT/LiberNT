
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/libernt/subsys)

spec2def(winsrv.dll winsrv.spec)

add_library(winsrv MODULE
    main.c
    ${CMAKE_CURRENT_BINARY_DIR}/winsrv.def)

set_module_type(winsrv win32dll UNICODE ENTRYPOINT DllMain 12)
add_delay_importlibs(winsrv user32)
add_importlibs(winsrv csrsrv win32u ntdll)
add_dependencies(winsrv psdk)
add_cd_file(TARGET winsrv DESTINATION reactos/system32 FOR all)
