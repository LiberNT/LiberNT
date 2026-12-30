
spec2def(dmstyle.dll dmstyle.spec)

list(APPEND SOURCE
    auditiontrack.c
    chordtrack.c
    commandtrack.c
    ../dmusic/dmobject.c
    dmstyle_main.c
    motiftrack.c
    mutetrack.c
    style.c
    styletrack.c)

add_library(dmstyle MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/dmstyle_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/dmstyle.def)

add_idl_reg_scripts(dmstyle registry dmstyle.idl)
set_module_type(dmstyle win32dll)
target_include_directories(dmstyle PRIVATE ${REACTOS_SOURCE_DIR}/dll/directx/wine/dmusic)
target_link_libraries(dmstyle dxguid uuid wine wine_dll_register wine_dll_canunload)
add_importlibs(dmstyle ole32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET dmstyle DESTINATION reactos/system32 FOR all)
set_wine_module_FIXME(dmstyle) # CORE-5743: No CONST_VTABLE
