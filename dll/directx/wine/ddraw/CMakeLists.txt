remove_definitions(-DD3D_UMD_INTERFACE_VERSION=${REACTOS_WDDM_EFFECTIVE_UMD_INTERFACE_VERSION})
add_definitions(-DD3D_UMD_INTERFACE_VERSION=${REACTOS_WDDM_TARGET_UMD_INTERFACE_VERSION})


spec2def(ddraw.dll ddraw.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    d3d7_core.cpp
    ddraw_d3d7.cpp
    ddraw_legacy.cpp
    ddraw_main.cpp
    ddraw_mode.cpp
    ddraw_device.cpp
    ddraw_surface.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/ddraw_stubs.c)

add_library(ddraw MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/ddraw.def)

add_idl_reg_scripts(ddraw registry ddraw_classes.idl)

set_property(TARGET ddraw PROPERTY CXX_STANDARD 20)
set_property(TARGET ddraw PROPERTY CXX_STANDARD_REQUIRED ON)
set_module_type(ddraw win32dll UNICODE)
target_link_libraries(ddraw rxd3d9core rxcommon cppstl cpprt uuid dxguid dx10guid)
add_importlibs(ddraw d3d11 dxgi d3dcompiler_47 user32 gdi32 comctl32 advapi32 version ucrtbase msvcrt kernel32 ntdll)
add_cd_file(TARGET ddraw DESTINATION reactos/system32 FOR all)
