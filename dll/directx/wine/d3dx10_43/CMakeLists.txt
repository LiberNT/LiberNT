
spec2def(d3dx10_43.dll d3dx10_43.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    async.c
    compiler.c
    d3dx10_43_main.c
    ../d3dx9_36/d3dx_helpers.c
    font.c
    mesh.c
    sprite.c
    texture.c
    ${CMAKE_CURRENT_BINARY_DIR}/d3dx10_43_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/d3dx10_43.def)

add_library(d3dx10_43 MODULE ${SOURCE} version.rc)
set_module_type(d3dx10_43 win32dll)
add_dependencies(d3dx10_43 d3d_idl_headers dxsdk)
target_include_directories(d3dx10_43 BEFORE PRIVATE ${REACTOS_SOURCE_DIR}/sdk/include/wine ${REACTOS_SOURCE_DIR}/dll/directx/wine/d3dx9_36)
target_compile_definitions(d3dx10_43 PRIVATE __WINESRC__ _USE_MATH_DEFINES copysignf=_copysignf D3DX10_SDK_VERSION=43)
target_link_libraries(d3dx10_43 dx10guid dxguid uuid wine crtheap oldnames)
add_importlibs(d3dx10_43 d3d10_1 d3dcompiler_47 d3dx9_36 usp10 gdi32 ole32 user32 msvcrt kernel32 ntdll)
add_delay_importlibs(d3dx10_43 windowscodecs)
add_cd_file(TARGET d3dx10_43 DESTINATION reactos/system32 FOR all)
