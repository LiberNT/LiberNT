spec2def(msado15.dll msado15.spec)

add_idl_headers(msado15_idlheader msado15_backcompat.idl msdasc.idl)

add_library(msado15 MODULE
    client_cursor.c
    command.c
    connection.c
    errors.c
    main.c
    recordset.c
    server_cursor.c
    stream.c
    ${CMAKE_CURRENT_BINARY_DIR}/msado15_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/msado15.def)

set_module_type(msado15 win32dll)
target_compile_definitions(msado15 PRIVATE __WINESRC__)
add_idl_reg_scripts(msado15 registry msado15_classes.idl)
add_idl_reg_scripts(msado15 regtypelib msado15_tlb.idl)
add_dependencies(msado15 msado15_idlheader)
target_link_libraries(msado15 uuid wine wine_dll_canunload wine_dll_register oldnames)
add_importlibs(msado15 oleaut32 ole32 msvcrt kernel32 ntdll)
add_cd_file(TARGET msado15 DESTINATION reactos/system32 FOR all)
