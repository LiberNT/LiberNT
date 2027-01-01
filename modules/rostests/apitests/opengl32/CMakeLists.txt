
add_executable(opengl32_apitest sw_evaluator.c sw_extensions.c sw_pixelformat.c wgl_swap_control.c wgl_desktop.c wgl_streaming.c wgl_fence_readback.c wgl_hidden_present.c wgl_context_rebind.c wgl_icd_adapter.c wgl_registered_icd.c wgl_flat_shading.c wgl_font_bitmaps.c wgl_font_outlines.c wgl_close_midrender.c wgl_front_facing.c wgl_scaled_attrib.c wgl_depth_blit.c wgl_color_blit.c wgl_render.c wgl_gears.c wgl_monitor_off.c wgl_quiet_init.c wgl_destroyed_window.c wgl_window_offset.c wgl_resize.c wgl_compose_present.c wgl_share_lists.c wgl_swap_layers.c wgl_core_profile.c testlist.c)
target_link_libraries(opengl32_apitest wine)
set_module_type(opengl32_apitest win32cui)
target_sources(opengl32_apitest PRIVATE wgl_gdi_over_frame.c)
add_importlibs(opengl32_apitest opengl32 dwmapi gdi32 user32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET opengl32_apitest)
