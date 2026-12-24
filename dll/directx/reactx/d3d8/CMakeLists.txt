
spec2def(d3d8.dll d3d8.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    convert.cpp
    device.cpp
    interface.cpp
    main.cpp
    resource.cpp)

add_library(d3d8 MODULE
    ${SOURCE}
    core.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/d3d8.def)

set_property(TARGET d3d8 PROPERTY CXX_STANDARD 20)
set_property(TARGET d3d8 PROPERTY CXX_STANDARD_REQUIRED ON)
set_module_type(d3d8 win32dll UNICODE)
target_link_libraries(d3d8 rxd3d9core rxcommon cppstl cpprt uuid dxguid)
add_importlibs(d3d8 user32 gdi32 comctl32 advapi32 version ucrtbase msvcrt kernel32 ntdll)
add_cd_file(TARGET d3d8 DESTINATION reactos/system32 FOR all)
