spec2def(d3d9.dll d3d9.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    d3d9_main.cpp
    d3d9_adapter.cpp
    d3d9_resources.cpp
    d3d9_shader.cpp
    d3d9_device.cpp)

add_library(d3d9 MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/d3d9_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/d3d9.def)

set_module_type(d3d9 win32dll UNICODE)
target_include_directories(d3d9 PRIVATE
    ${REACTOS_SOURCE_DIR}/sdk/include/psdk
    ${REACTOS_SOURCE_DIR}/sdk/include/dxsdk)
target_link_libraries(d3d9 cpprt uuid dxguid)
add_importlibs(d3d9 d3d11 dxgi d3dcompiler_47 user32 gdi32 msvcrt kernel32 ntdll)
add_dependencies(d3d9 psdk d3d_idl_headers)
add_cd_file(TARGET d3d9 DESTINATION reactos/system32 FOR all)
