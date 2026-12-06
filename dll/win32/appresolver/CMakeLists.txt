
spec2def(appresolver.dll appresolver.spec)

list(APPEND SOURCE
    appresolver.c)

add_library(appresolver MODULE
    ${SOURCE}
    appresolver.rc
    ${CMAKE_CURRENT_BINARY_DIR}/appresolver.def)

set_module_type(appresolver win32dll)
add_idl_reg_scripts(appresolver registry appresolver_classes.idl)
target_link_libraries(appresolver uuid wine wine_dll_canunload wine_dll_register)
add_importlibs(appresolver shell32 ole32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET appresolver DESTINATION reactos/system32 FOR all)
