# Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
# SPDX-License-Identifier: GPL-3.0-or-later

add_executable(dwmstack_apitest move_region.c gpu_output.c gpu_layout.c canvas.c background_effect.c blur_shader.c composition_effects.c composition_info.c composition_timing.c damage_split.c dcomp_detach.c motion_cost.c opaque_layers.c partial_redraw.c repair_set.c web_page.c present_cost.c present_damage.c resize_frames.c blur_finish.c blur_scale.c blur_strength.c glass_tint.c rim_light.c caption_cache.c client_format.c close_transition.c gpu_transition.c composition_hold.c desktop_erase.c dwmstack.c dwm_restart.c dwm_restart_content.cpp dwm_second.c dx_client_extent.c event_poll.c fallback_visibility.c gpu_prepare.c flush_alpha.c flush_desktop.c first_use.c flush_gdi.c flush_idle.c blur_reuse.c client_copy.c glass_frame.c shadow_reuse.c flush_wait.c frame_content.c gpu_retry.c idle_cost.c idle_update.c layered_flush.c mode_switch.c monitor_power.c open_transition.c material_key.c maximized_bounds.c own_caption_bounds.c prop_damage.c pointer_image.c remote_materials.c scene_cache.c minimized_buffer.c replaced_buffer.c screen_copy.c screen_reads.c theme_glass.c theme_tint.c wallpaper_dim.c window_region.c window_thread.c window_shadow.c progressive_blur.c glass_adaptive.c glass_edge.c independent_flip.c
               extended_caption_buttons.c extended_frame_fill.c
               frame_buttons.c frame_outline.c ${REACTOS_SOURCE_DIR}/base/system/dwm/framebuttons.c
               ${REACTOS_SOURCE_DIR}/base/system/dwm/settings.c ${REACTOS_SOURCE_DIR}/base/system/dwm/compinfo.c
               ${REACTOS_SOURCE_DIR}/base/system/dwm/windowthread.c vblank_clock.c testlist.c)
target_include_directories(dwmstack_apitest PRIVATE ${REACTOS_SOURCE_DIR}/base/system)
set_module_type(dwmstack_apitest win32cui)
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    target_link_options(dwmstack_apitest PRIVATE
        -Wl,-Xlink=/version:10.0
        -Wl,--major-subsystem-version,10
        -Wl,--minor-subsystem-version,0)
endif()
add_dependencies(dwmstack_apitest d3d_idl_headers)
target_link_libraries(dwmstack_apitest wine dxguid dx10guid uuid)
add_importlibs(dwmstack_apitest d3d11 dxgi dwmapi shell32 advapi32 ole32 oleaut32 user32 gdi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET dwmstack_apitest)
