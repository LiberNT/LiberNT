spec2def(oledb32.dll oledb32.spec)

add_library(oledb32 MODULE
    dataconvert.c
    datainit.c
    dslocator.c
    enumerator.c
    errorinfo.c
    initstring.c
    main.c
    oledb32.rc
    pool.c
    prompt.c
    rowposition.c
    rowset.c
    ${CMAKE_CURRENT_BINARY_DIR}/oledb32_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/oledb32.def)

set_module_type(oledb32 win32dll)
target_compile_definitions(oledb32 PRIVATE __WINESRC__)
target_compile_options(oledb32 PRIVATE -Wno-pointer-sign)
add_idl_reg_scripts(oledb32 registry oledb32_classes.idl)
add_idl_reg_scripts(oledb32 regtypelib oledb32_typelib.idl)
add_dependencies(oledb32 psdk)
target_link_libraries(oledb32 uuid wine wine_dll_canunload wine_dll_register oldnames)
add_importlibs(oledb32 oleaut32 ole32 comctl32 comdlg32 user32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET oledb32 DESTINATION libernt/system32 FOR all)
