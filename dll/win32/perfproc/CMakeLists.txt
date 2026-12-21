
spec2def(perfproc.dll perfproc.spec)

add_library(perfproc MODULE
    perfproc.c
    ${CMAKE_CURRENT_BINARY_DIR}/perfproc.def)

set_module_type(perfproc win32dll)
target_link_libraries(perfproc perfprov)
add_importlibs(perfproc msvcrt kernel32 ntdll)
add_cd_file(TARGET perfproc DESTINATION reactos/system32 FOR all)
