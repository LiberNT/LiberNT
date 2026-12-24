remove_definitions(-DD3D_UMD_INTERFACE_VERSION=${REACTOS_WDDM_EFFECTIVE_UMD_INTERFACE_VERSION})
add_definitions(-DD3D_UMD_INTERFACE_VERSION=0x2003)

spec2def(softgpud3d9.dll softgpud3d9.spec)

list(APPEND SOURCE
    ../reactx/d3d9/vertexvm.cpp
    shader.cpp
    adapter.cpp
    device.cpp
    draw.cpp
    raster.cpp
    resource.cpp
    texture.cpp)

add_library(softgpud3d9 MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/softgpud3d9.def)

set_property(TARGET softgpud3d9 PROPERTY CXX_STANDARD 20)
set_property(TARGET softgpud3d9 PROPERTY CXX_STANDARD_REQUIRED ON)
set_module_type(softgpud3d9 win32dll UNICODE)
target_link_libraries(softgpud3d9 cppstl cpprt)
add_importlibs(softgpud3d9 user32 msvcrt kernel32 ntdll)
add_dependencies(softgpud3d9 psdk)
add_cd_file(TARGET softgpud3d9 DESTINATION reactos/system32 FOR all)
