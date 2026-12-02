
spec2def(gameux.dll gameux.spec)

list(APPEND SOURCE
    factory.c
    gameexplorer.c
    gamestatistics.c)

add_library(gameux MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/gameux_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/gameux.def)

add_idl_reg_scripts(gameux regtypelib gameux_tlb.idl)
set_module_type(gameux win32dll)
add_dependencies(gameux stdole2)
target_link_libraries(gameux wine wine_dll_register wine_dll_canunload uuid)
add_importlibs(gameux shell32 oleaut32 ole32 user32 advapi32 shlwapi msvcrt kernel32 ntdll)
add_cd_file(TARGET gameux DESTINATION reactos/system32 FOR all)
target_compile_definitions(gameux PRIVATE __WINESRC__)
set_wine_module(gameux)
