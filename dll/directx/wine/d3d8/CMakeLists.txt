spec2def(d3d8.dll d3d8.spec ADD_IMPORTLIB)

add_library(d3d8 MODULE
    d3d8_bridge.cpp
    d3d8_main.cpp
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/d3d8.def)

set_module_type(d3d8 win32dll UNICODE)
target_include_directories(d3d8 PRIVATE
    ${REACTOS_SOURCE_DIR}/sdk/include/psdk
    ${REACTOS_SOURCE_DIR}/sdk/include/dxsdk)
target_link_libraries(d3d8 cpprt dxguid uuid)
add_importlibs(d3d8 d3d9 user32 gdi32 msvcrt kernel32 ntdll)
add_dependencies(d3d8 psdk d3d_idl_headers)
add_cd_file(TARGET d3d8 DESTINATION reactos/system32 FOR all)
