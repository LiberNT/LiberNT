
spec2def(d3dx11_42.dll d3dx11_42.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    d3dx11_42_main.c
    ${CMAKE_CURRENT_BINARY_DIR}/d3dx11_42_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/d3dx11_42.def)

add_library(d3dx11_42 MODULE ${SOURCE} version.rc)
set_module_type(d3dx11_42 win32dll)
add_dependencies(d3dx11_42 d3d_idl_headers dxsdk)
target_include_directories(d3dx11_42 BEFORE PRIVATE ${REACTOS_SOURCE_DIR}/sdk/include/wine ${REACTOS_SOURCE_DIR}/dll/directx/wine/d3dx9_36)
target_compile_definitions(d3dx11_42 PRIVATE __WINESRC__ _USE_MATH_DEFINES copysignf=_copysignf D3DX11_SDK_VERSION=42)
target_link_libraries(d3dx11_42 dx10guid dxguid uuid wine)
add_importlibs(d3dx11_42 d3dcompiler_47 d3dx11_43 msvcrt kernel32 ntdll)
add_cd_file(TARGET d3dx11_42 DESTINATION reactos/system32 FOR all)
