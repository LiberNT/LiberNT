
add_definitions(-DUSE_WINE_TODOS -DD3DX11_SDK_VERSION=43)
add_executable(d3dx11_43_winetest d3dx11.c testlist.c)
target_compile_definitions(d3dx11_43_winetest PRIVATE CONST_VTABLE WINETEST_USE_DBGSTR_LONGLONG WINETEST_USE_DBG_SPRINTF)
target_compile_options(d3dx11_43_winetest PRIVATE "SHELL:-include wine/debug.h")
target_link_libraries(d3dx11_43_winetest wine)
set_module_type(d3dx11_43_winetest win32cui)
add_importlibs(d3dx11_43_winetest d3dx11_43 ole32 user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET d3dx11_43_winetest)
