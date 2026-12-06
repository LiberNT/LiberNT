
include_directories(${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/fluidsynth/include)

spec2def(dmsynth.dll dmsynth.spec)

list(APPEND SOURCE
    dmsynth_main.c
    synth.c
    synthsink.c)

add_library(dmsynth MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/dmsynth_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/dmsynth.def)

add_idl_reg_scripts(dmsynth registry dmsynth.idl)
set_module_type(dmsynth win32dll)
target_include_directories(dmsynth PRIVATE ${REACTOS_SOURCE_DIR}/dll/directx/wine/dmusic)
target_link_libraries(dmsynth fluidsynth dxguid uuid wine wine_dll_register wine_dll_canunload)
add_importlibs(dmsynth ole32 advapi32 user32 msvcrt kernel32 ntdll)
add_cd_file(TARGET dmsynth DESTINATION reactos/system32 FOR all)
set_wine_module_FIXME(dmsynth) # CORE-5743: No CONST_VTABLE
