
spec2def(ddraw.dll ddraw.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    ddraw_main.cpp
    ddraw_device.cpp
    ddraw_surface.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/ddraw_stubs.c)

add_library(ddraw MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/ddraw.def)

set_module_type(ddraw win32dll)
target_link_libraries(ddraw cpprt uuid dxguid dx10guid)
add_importlibs(ddraw d3d11 dxgi d3dcompiler_47 advapi32 gdi32 user32 msvcrt kernel32 ntdll)
add_cd_file(TARGET ddraw DESTINATION reactos/system32 FOR all)
