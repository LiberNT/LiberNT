spec2def(dxgi.dll dxgi.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    adapter.c
    duplication.c
    dxgi_main.c
    factory.c
    output.c
    reactos.c
    status.c
    swapchain.c
    utils.c)

add_library(dxgi MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/dxgi.def
    ${CMAKE_CURRENT_BINARY_DIR}/dxgi_stubs.c)

set_module_type(dxgi win32dll)
target_compile_definitions(dxgi PRIVATE __WINESRC__ REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
target_include_directories(dxgi PRIVATE
    ${REACTOS_SOURCE_DIR}/sdk/include/ddk
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt)
add_importlibs(dxgi dcomp win32u gdi32 advapi32 user32 msvcrt kernel32 ntdll)
add_delay_importlibs(dxgi cfgmgr32 powrprof)
target_include_directories(dxgi PRIVATE ${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/vkd3d/include)
target_link_libraries(dxgi dx10guid uuid wine dwmkclient)
add_delay_importlibs(dxgi d3d12vk)
add_dependencies(dxgi d3d_idl_headers wineheaders)
add_cd_file(TARGET dxgi DESTINATION reactos/system32 FOR all)
set_wine_module_FIXME(dxgi)
