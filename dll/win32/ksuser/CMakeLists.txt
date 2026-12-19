
add_definitions(-D_KSDDK_)
spec2def(ksuser.dll ksuser.spec ADD_IMPORTLIB)

add_library(ksuser MODULE
    ksuser.c
    ksuser.rc
    ${CMAKE_CURRENT_BINARY_DIR}/ksuser.def)

set_module_type(ksuser win32dll UNICODE)
add_importlibs(ksuser msvcrt kernel32 ntdll)
add_dependencies(ksuser xdk psdk)
add_cd_file(TARGET ksuser DESTINATION reactos/system32 FOR all)
