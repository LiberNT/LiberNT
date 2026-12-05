
spec2def(dmloader.dll dmloader.spec)

list(APPEND SOURCE
    container.c
    debug.c
    dmloader_main.c
    ../dmusic/dmobject.c
    loader.c
    loaderstream.c)

add_library(dmloader MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/dmloader_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/dmloader.def)

add_idl_reg_scripts(dmloader registry dmloader.idl)
set_module_type(dmloader win32dll)
target_include_directories(dmloader PRIVATE ${REACTOS_SOURCE_DIR}/dll/directx/wine/dmusic)
target_link_libraries(dmloader dxguid uuid wine wine_dll_register wine_dll_canunload)
add_importlibs(dmloader ole32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET dmloader DESTINATION reactos/system32 FOR all)
set_wine_module_FIXME(dmloader) # CORE-5743: No CONST_VTABLE
