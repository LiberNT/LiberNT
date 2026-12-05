
spec2def(ddrawex.dll ddrawex.spec)

list(APPEND SOURCE
    ddraw.c
    main.c
    surface.c
    ${CMAKE_CURRENT_BINARY_DIR}/ddrawex_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/ddrawex.def)

add_library(ddrawex MODULE ${SOURCE} version.rc)
add_idl_reg_scripts(ddrawex registry ddrawex.idl)
set_module_type(ddrawex win32dll)
target_compile_definitions(ddrawex PRIVATE __WINESRC__)
target_link_libraries(ddrawex uuid dxguid wine wine_dll_register wine_dll_canunload)
add_importlibs(ddrawex ddraw ole32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET ddrawex DESTINATION reactos/system32 FOR all)
set_wine_module(ddrawex)
