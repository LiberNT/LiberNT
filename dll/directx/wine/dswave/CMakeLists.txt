
spec2def(dswave.dll dswave.spec)

list(APPEND SOURCE
    ../dmusic/dmobject.c
    dswave_main.c
    ../dmusic/wave.c)

add_library(dswave MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/dswave_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/dswave.def)

add_idl_reg_scripts(dswave registry dswave.idl)
set_module_type(dswave win32dll)
target_include_directories(dswave PRIVATE ${LIBERNT_SOURCE_DIR}/dll/directx/wine/dmusic)
target_link_libraries(dswave dxguid uuid wine wine_dll_register wine_dll_canunload)
add_delay_importlibs(dswave msacm32)
add_importlibs(dswave ole32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET dswave DESTINATION libernt/system32 FOR all)
set_wine_module_FIXME(dswave) # CORE-5743: No CONST_VTABLE
