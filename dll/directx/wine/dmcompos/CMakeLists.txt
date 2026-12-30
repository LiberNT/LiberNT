
spec2def(dmcompos.dll dmcompos.spec)

list(APPEND SOURCE
    chordmap.c
    chordmaptrack.c
    composer.c
    dmcompos_main.c
    ../dmusic/dmobject.c
    signposttrack.c)

add_library(dmcompos MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/dmcompos_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/dmcompos.def)

add_idl_reg_scripts(dmcompos registry dmcompos.idl)
set_module_type(dmcompos win32dll)
target_include_directories(dmcompos PRIVATE ${REACTOS_SOURCE_DIR}/dll/directx/wine/dmusic)
target_link_libraries(dmcompos dxguid uuid wine wine_dll_register wine_dll_canunload)
add_importlibs(dmcompos ole32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET dmcompos DESTINATION reactos/system32 FOR all)
set_wine_module_FIXME(dmcompos) # CORE-5743: No CONST_VTABLE
