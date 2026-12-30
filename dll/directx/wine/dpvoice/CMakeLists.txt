
spec2def(dpvoice.dll dpvoice.spec)

list(APPEND SOURCE
    client.c
    main.c
    server.c
    ${CMAKE_CURRENT_BINARY_DIR}/dpvoice_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/dpvoice.def)

add_library(dpvoice MODULE ${SOURCE} version.rc)
add_idl_reg_scripts(dpvoice registry dpvoice.idl)
set_module_type(dpvoice win32dll)
target_compile_definitions(dpvoice PRIVATE __WINESRC__)
target_link_libraries(dpvoice uuid dxguid wine wine_dll_register wine_dll_canunload)
add_importlibs(dpvoice msvcrt kernel32 ntdll)
add_cd_file(TARGET dpvoice DESTINATION reactos/system32 FOR all)
set_wine_module(dpvoice)
