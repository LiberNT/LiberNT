
add_subdirectory(contracts)

spec2def(monohost.dll monohost.spec)

add_library(monohost MODULE
    assembly.c
    config.c
    contracts.c
    cordebug.c
    corruntimehost.c
    metadata.c
    metahost.c
    monohost.c
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/monohost.def)

set_source_files_properties(metahost.c PROPERTIES COMPILE_DEFINITIONS "INSTALL_DATADIR=\"/usr/share\"")
set_module_type(monohost win32dll)
target_link_libraries(monohost uuid wine wine_dll_canunload)
add_importlibs(monohost dbghelp advapi32 shell32 ole32 oleaut32 shlwapi msvcrt kernel32 ntdll)
add_cd_file(TARGET monohost DESTINATION reactos/system32 FOR all)
set_wine_module_FIXME(monohost) # CORE-5743: No CONST_VTABLE
