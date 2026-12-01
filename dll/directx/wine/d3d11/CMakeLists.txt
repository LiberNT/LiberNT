spec2def(d3d11.dll d3d11.spec ADD_IMPORTLIB)

if(REACTOS_USE_WDDM)
    list(APPEND SOURCE
        d3d11_main.c
        native.cpp
        native_on12.cpp
        weakref.c
        winrt.c)
    set_source_files_properties(native.cpp PROPERTIES
        INCLUDE_DIRECTORIES "${REACTOS_SOURCE_DIR}/sdk/include/ddk;${REACTOS_SOURCE_DIR}/sdk/include/psdk")
    set_source_files_properties(native_on12.cpp PROPERTIES
        COMPILE_DEFINITIONS "WIDL_EXPLICIT_AGGREGATE_RETURNS")
else()
    list(APPEND SOURCE
        async.c
        buffer.c
        d3d11_main.c
        decoder.c
        device.c
        inputlayout.c
        on12.c
        shader.c
        state.c
        texture.c
        utils.c
        view.c
        weakref.c
        winrt.c)
endif()

add_library(d3d11 MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/d3d11.def
    ${CMAKE_CURRENT_BINARY_DIR}/d3d11_stubs.c)

set_module_type(d3d11 win32dll)
target_compile_definitions(d3d11 PRIVATE __WINESRC__)
if(REACTOS_USE_WDDM)
    target_compile_definitions(d3d11 PRIVATE REACTOS_D3D11_NATIVE_UMD)
    target_link_libraries(d3d11 cpprt)
    add_importlibs(d3d11 dxgi win32u user32 gdi32 msvcrt kernel32 ntdll)
else()
    add_importlibs(d3d11 dxgi d3dwine gdi32 msvcrt kernel32 ntdll)
endif()
target_link_libraries(d3d11 vkd3d_shader dx10guid uuid wine)
add_delay_importlibs(d3d11 combase)
add_dependencies(d3d11 d3d_idl_headers wineheaders)
add_cd_file(TARGET d3d11 DESTINATION reactos/system32 FOR all)
set_wine_module_FIXME(d3d11)

if(MSVC)
    remove_target_compile_option(d3d11 "/we4098")
    remove_target_compile_option(d3d11 "/we4133")
endif()
