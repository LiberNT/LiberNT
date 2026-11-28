
spec2def(dmscript.dll dmscript.spec)

list(APPEND SOURCE
    ../dmusic/dmobject.c
    dmscript_main.c
    script.c
    scripttrack.c)

add_library(dmscript MODULE
    ${SOURCE}
    version.rc
    rsrc.rc
    ${CMAKE_CURRENT_BINARY_DIR}/dmscript_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/dmscript.def)

add_idl_reg_scripts(dmscript registry dmscript.idl)
set_module_type(dmscript win32dll)
target_include_directories(dmscript PRIVATE ${REACTOS_SOURCE_DIR}/dll/directx/wine/dmusic)
target_link_libraries(dmscript dxguid uuid wine wine_dll_register wine_dll_canunload)
add_importlibs(dmscript ole32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET dmscript DESTINATION reactos/system32 FOR all)
set_wine_module_FIXME(dmscript) # CORE-5743: No CONST_VTABLE
