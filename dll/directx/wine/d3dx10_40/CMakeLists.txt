
spec2def(d3dx10_40.dll d3dx10_40.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    d3dx10_40_main.c
    ${CMAKE_CURRENT_BINARY_DIR}/d3dx10_40_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/d3dx10_40.def)

add_library(d3dx10_40 MODULE ${SOURCE} version.rc)
set_module_type(d3dx10_40 win32dll)
add_dependencies(d3dx10_40 d3d_idl_headers dxsdk)
target_include_directories(d3dx10_40 BEFORE PRIVATE ${REACTOS_SOURCE_DIR}/sdk/include/wine ${REACTOS_SOURCE_DIR}/dll/directx/wine/d3dx9_36)
target_compile_definitions(d3dx10_40 PRIVATE __WINESRC__ _USE_MATH_DEFINES copysignf=_copysignf)
target_link_libraries(d3dx10_40 dx10guid dxguid uuid wine)
add_importlibs(d3dx10_40 msvcrt kernel32 ntdll)
add_cd_file(TARGET d3dx10_40 DESTINATION reactos/system32 FOR all)
