
add_executable(d3d11_apitest adapter_selection.c cb_offset.c clear_view.c hal_render.c hal_resource.c map_default.c null_swapchain_desc.c shader_cache.c testlist.c warp_device.c warp_fl11.c winrt_interop.c)
target_link_libraries(d3d11_apitest wine dxguid dx10guid uuid)
set_module_type(d3d11_apitest win32cui)
add_dependencies(d3d11_apitest d3d_idl_headers)
add_importlibs(d3d11_apitest d3d11 dxgi d3dcompiler_47 psapi combase ole32 gdi32 user32 msvcrt kernel32)
add_rostests_file(TARGET d3d11_apitest)
