
spec2def(dmband.dll dmband.spec)

list(APPEND SOURCE
    ../dmusic/band.c
    bandtrack.c
    dmband_main.c
    ../dmusic/dmobject.c)

add_library(dmband MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/dmband_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/dmband.def)

add_idl_reg_scripts(dmband registry dmband.idl)
set_module_type(dmband win32dll)
target_include_directories(dmband PRIVATE ${REACTOS_SOURCE_DIR}/dll/directx/wine/dmusic)
target_link_libraries(dmband dxguid uuid wine wine_dll_register wine_dll_canunload)
add_importlibs(dmband ole32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET dmband DESTINATION reactos/system32 FOR all)
set_wine_module_FIXME(dmband) # CORE-5743: No CONST_VTABLE
