spec2def(d3d10_1core.dll d3d10_1core.spec ADD_IMPORTLIB)

add_library(d3d10_1core MODULE
    d3d10_1core.c
    d3d10_1core.rc
    ${CMAKE_CURRENT_BINARY_DIR}/d3d10_1core.def
    ${CMAKE_CURRENT_BINARY_DIR}/d3d10_1core_stubs.c)

set_module_type(d3d10_1core win32dll)
add_importlibs(d3d10_1core d3d11 msvcrt kernel32 ntdll)
add_dependencies(d3d10_1core d3d_idl_headers)
add_cd_file(TARGET d3d10_1core DESTINATION reactos/system32 FOR all)
