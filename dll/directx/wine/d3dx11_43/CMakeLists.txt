
spec2def(d3dx11_43.dll d3dx11_43.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    async.c
    d3dx11_43_main.c
    ../d3dx9_36/d3dx_helpers.c
    texture.c
    ${CMAKE_CURRENT_BINARY_DIR}/d3dx11_43_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/d3dx11_43.def)

add_library(d3dx11_43 MODULE ${SOURCE} version.rc)
set_module_type(d3dx11_43 win32dll)
add_dependencies(d3dx11_43 d3d_idl_headers dxsdk)
target_include_directories(d3dx11_43 BEFORE PRIVATE ${REACTOS_SOURCE_DIR}/sdk/include/wine ${REACTOS_SOURCE_DIR}/dll/directx/wine/d3dx9_36)
target_compile_definitions(d3dx11_43 PRIVATE __WINESRC__ _USE_MATH_DEFINES copysignf=_copysignf D3DX11_SDK_VERSION=43)
target_link_libraries(d3dx11_43 dx10guid dxguid uuid wine crtheap oldnames)
add_importlibs(d3dx11_43 d3dcompiler_47 gdi32 ole32 user32 msvcrt kernel32 ntdll)
add_delay_importlibs(d3dx11_43 windowscodecs)
add_cd_file(TARGET d3dx11_43 DESTINATION reactos/system32 FOR all)
