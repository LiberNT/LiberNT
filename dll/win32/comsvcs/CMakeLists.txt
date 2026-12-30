
spec2def(comsvcs.dll comsvcs.spec ADD_IMPORTLIB)

add_idl_headers(comsvcs_idlheader comsvcs_classes.idl)

list(APPEND SOURCE
    guid.c
    main.c
    property.c
    comsvcs_private.h)

add_library(comsvcs MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/comsvcs_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/comsvcs.def)

set_module_type(comsvcs win32dll)
target_compile_definitions(comsvcs PRIVATE __WINESRC__)
target_link_libraries(comsvcs wine wine_dll_register wine_dll_canunload uuid)
add_idl_reg_scripts(comsvcs registry comsvcs_classes.idl)
add_idl_reg_scripts(comsvcs regtypelib comsvcs_tlb.idl)
add_dependencies(comsvcs comsvcs_idlheader stdole2)
add_importlibs(comsvcs ole32 msvcrt kernel32 ntdll)
add_cd_file(TARGET comsvcs DESTINATION reactos/system32 FOR all)
set_wine_module(comsvcs)
