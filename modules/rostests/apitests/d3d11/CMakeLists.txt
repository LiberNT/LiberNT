add_executable(d3d11_apitest cb_offset.c clear_view.c hal_render.c hal_resource.c kmt_forwards.c map_default.c null_swapchain_desc.c testlist.c warp_device.c winrt_interop.c)
add_executable(d3d11_apitest cb_offset.c clear_view.c hal_render.c hal_resource.c map_default.c null_output.c null_swapchain_desc.c testlist.c warp_device.c winrt_interop.c)

add_executable(d3d11_apitest cb_offset.c clear_view.c format_rules.c hal_render.c hal_resource.c hazards.c indirect_rules.c map_default.c null_output.c null_swapchain_desc.c om_uavs.c optional_get.c so_rules.c query_rules.c state_rules.c stencil_ref.c testlist.c texture_rules.c uav_slots.c va_bits.c viewport_rules.c warp_device.c winrt_interop.c)
target_link_libraries(d3d11_apitest wine dxguid dx10guid uuid)
set_module_type(d3d11_apitest win32cui)
add_dependencies(d3d11_apitest d3d_idl_headers)
add_importlibs(d3d11_apitest d3d11 dxgi d3dcompiler_47 combase ole32 user32 gdi32 msvcrt kernel32)
add_rostests_file(TARGET d3d11_apitest)
