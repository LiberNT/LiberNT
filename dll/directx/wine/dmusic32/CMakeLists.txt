
spec2def(dmusic32.dll dmusic32.spec)

list(APPEND SOURCE
    dmusic32_main.c)

add_library(dmusic32 MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/dmusic32_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/dmusic32.def)

set_module_type(dmusic32 win32dll)
target_include_directories(dmusic32 PRIVATE ${REACTOS_SOURCE_DIR}/dll/directx/wine/dmusic)
target_link_libraries(dmusic32 dxguid uuid wine)
add_importlibs(dmusic32  msvcrt kernel32 ntdll)
add_cd_file(TARGET dmusic32 DESTINATION reactos/system32 FOR all)
set_wine_module_FIXME(dmusic32) # CORE-5743: No CONST_VTABLE
