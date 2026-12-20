
spec2def(graphicscapture.dll graphicscapture.spec)

list(APPEND SOURCE
    item.c
    main.c
    pool.c
    ${REACTOS_SOURCE_DIR}/dll/directx/wine/d3d11/weakref.c
    private.h)

add_library(graphicscapture MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/graphicscapture.def
    ${CMAKE_CURRENT_BINARY_DIR}/graphicscapture_stubs.c)

target_include_directories(graphicscapture PRIVATE ${REACTOS_SOURCE_DIR}/dll/directx/wine/d3d11)
add_idl_reg_scripts(graphicscapture winrt classes.idl)
set_module_type(graphicscapture win32dll)
target_compile_definitions(graphicscapture PRIVATE __WINESRC__)
target_link_libraries(graphicscapture uuid dxguid wine)
add_importlibs(graphicscapture combase d3d11 dwmapi user32 gdi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET graphicscapture DESTINATION reactos/system32 FOR all)
