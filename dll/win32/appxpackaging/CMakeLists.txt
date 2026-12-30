
spec2def(appxpackaging.dll appxpackaging.spec)

list(APPEND SOURCE
    blockmap.c
    bundle.c
    main.c
    manifest.c
    object.c
    package.c
    appxpackaging_p.h)

add_library(appxpackaging MODULE
    ${SOURCE}
    appxpackaging.rc
    ${CMAKE_CURRENT_BINARY_DIR}/appxpackaging.def)

add_idl_reg_scripts(appxpackaging registry appxpackaging_classes.idl)
set_module_type(appxpackaging win32dll UNICODE)
target_link_libraries(appxpackaging appxpackage uuid wine_dll_register zlib)
add_importlibs(appxpackaging bcrypt urlmon xmllite ole32 msvcrt kernel32 ntdll)
add_dependencies(appxpackaging psdk)
add_cd_file(TARGET appxpackaging DESTINATION libernt/system32 FOR all)
