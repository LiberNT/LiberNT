
/*
 * PROJECT:     LiberNT API tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DWM stack API-test registration
 */

#define STANDALONE
#include <apitest.h>

extern void func_caption_none(void);
extern void func_dx_client_extent(void);
extern void func_composition_effects(void);
extern void func_composition_info(void);
extern void func_composition_timing(void);
extern void func_damage_split(void);
extern void func_dcomp_detach(void);
extern void func_destroy_frames(void);
extern void func_motion_cost(void);
extern void func_opaque_layers(void);
extern void func_partial_redraw(void);
extern void func_repair_set(void);
extern void func_web_page(void);
extern void func_present_cost(void);
extern void func_present_damage(void);
extern void func_resize_between(void);
extern void func_resize_frames(void);
extern void func_layered_child(void);
extern void func_layered_child_restart(void);
extern void func_layered_flush(void);
extern void func_background_effect(void);
extern void func_blur_shader(void);
extern void func_blur_finish(void);
extern void func_blur_reuse(void);
extern void func_client_copy(void);
extern void func_glass_frame(void);
extern void func_shadow_reuse(void);
extern void func_blur_scale(void);
extern void func_blur_strength(void);
extern void func_dwmstack(void);
extern void func_dwm_restart(void);
extern void func_dwm_restart_content(void);
extern void func_dwm_second(void);
extern void func_rim_light(void);
extern void func_client_format(void);
extern void func_gpu_transition(void);
extern void func_close_transition(void);
extern void func_close_transition_exit(void);
extern void func_close_transition_order(void);
extern void func_close_transition_wallpaper(void);
extern void func_composition_hold(void);
extern void func_minimized_buffer(void);
extern void func_publish_flags(void);
extern void func_independent_flip(void);
extern void func_replaced_buffer(void);
extern void func_desktop_erase(void);
extern void func_event_poll(void);
extern void func_fallback_visibility(void);
extern void func_gpu_prepare(void);
extern void func_flush_alpha(void);
extern void func_flush_dc(void);
extern void func_first_use(void);
extern void func_flush_gdi(void);
extern void func_flush_idle(void);
extern void func_flush_gone(void);
extern void func_flush_held(void);
extern void func_flush_remote(void);
extern void func_flush_undrawn(void);
extern void func_flush_tree(void);
extern void func_flush_desktop(void);
extern void func_frame_content(void);
extern void func_frame_opaque_paint(void);
extern void func_extended_caption_buttons(void);
extern void func_extended_frame_fill(void);
extern void func_frame_buttons(void);
extern void func_frame_outline(void);
extern void func_canvas(void);
extern void func_gpu_layout(void);
extern void func_gpu_output(void);
extern void func_gpu_retry(void);
extern void func_idle_cost(void);
extern void func_idle_update(void);
extern void func_mode_switch(void);
extern void func_monitor_power(void);
extern void func_open_transition(void);
extern void func_maximized_bounds(void);
extern void func_frameless_outline(void);
extern void func_own_caption_bounds(void);
extern void func_shadow_edges(void);
extern void func_prop_damage(void);
extern void func_pointer_image(void);
extern void func_glass_tint(void);
extern void func_remote_materials(void);
extern void func_scene_cache(void);
extern void func_screen_reads(void);
extern void func_screen_reads_restart(void);
extern void func_material_key(void);
extern void func_theme_glass(void);
extern void func_theme_tint(void);
extern void func_wallpaper_dim(void);
extern void func_vblank_clock(void);
extern void func_window_shadow(void);
extern void func_window_thread(void);
extern void func_progressive_blur(void);
extern void func_glass_adaptive(void);
extern void func_glass_edge(void);
extern void func_window_region(void);

const struct test winetest_testlist[] =
{
    { "caption_none", func_caption_none },
    { "composition_effects", func_composition_effects },
    { "composition_info", func_composition_info },
    { "composition_timing", func_composition_timing },
    { "damage_split", func_damage_split },
    { "dcomp_detach", func_dcomp_detach },
    { "destroy_frames", func_destroy_frames },
    { "motion_cost", func_motion_cost },
    { "opaque_layers", func_opaque_layers },
    { "partial_redraw", func_partial_redraw },
    { "repair_set", func_repair_set },
    { "web_page", func_web_page },
    { "present_cost", func_present_cost },
    { "present_damage", func_present_damage },
    { "resize_between", func_resize_between },
    { "resize_frames", func_resize_frames },
    { "layered_child", func_layered_child },
    { "layered_child_restart", func_layered_child_restart },
    { "layered_flush", func_layered_flush },
    { "background_effect", func_background_effect },
    { "blur_shader", func_blur_shader },
    { "blur_finish", func_blur_finish },
    { "blur_reuse", func_blur_reuse },
    { "client_copy", func_client_copy },
    { "glass_frame", func_glass_frame },
    { "shadow_reuse", func_shadow_reuse },
    { "blur_scale", func_blur_scale },
    { "blur_strength", func_blur_strength },
    { "dwmstack", func_dwmstack },
    { "rim_light", func_rim_light },
    { "client_format", func_client_format },
    { "gpu_transition", func_gpu_transition },
    { "close_transition", func_close_transition },
    { "close_transition_exit", func_close_transition_exit },
    { "close_transition_order", func_close_transition_order },
    { "close_transition_wallpaper", func_close_transition_wallpaper },
    { "composition_hold", func_composition_hold },
    { "minimized_buffer", func_minimized_buffer },
    { "publish_flags", func_publish_flags },
    { "independent_flip", func_independent_flip },
    { "replaced_buffer", func_replaced_buffer },
    { "desktop_erase", func_desktop_erase },
    { "event_poll", func_event_poll },
    { "fallback_visibility", func_fallback_visibility },
    { "gpu_prepare", func_gpu_prepare },
    { "flush_alpha", func_flush_alpha },
    { "flush_dc", func_flush_dc },
    { "first_use", func_first_use },
    { "flush_gdi", func_flush_gdi },
    { "flush_idle", func_flush_idle },
    { "flush_gone", func_flush_gone },
    { "flush_held", func_flush_held },
    { "flush_remote", func_flush_remote },
    { "flush_undrawn", func_flush_undrawn },
    { "flush_tree", func_flush_tree },
    { "flush_desktop", func_flush_desktop },
    { "frame_content", func_frame_content },
    { "frame_opaque_paint", func_frame_opaque_paint },
    { "extended_caption_buttons", func_extended_caption_buttons },
    { "extended_frame_fill", func_extended_frame_fill },
    { "frame_buttons", func_frame_buttons },
    { "frame_outline", func_frame_outline },
    { "canvas", func_canvas },
    { "gpu_layout", func_gpu_layout },
    { "gpu_output", func_gpu_output },
    { "gpu_retry", func_gpu_retry },
    { "idle_cost", func_idle_cost },
    { "idle_update", func_idle_update },
    { "mode_switch", func_mode_switch },
    { "monitor_power", func_monitor_power },
    { "open_transition", func_open_transition },
    { "maximized_bounds", func_maximized_bounds },
    { "frameless_outline", func_frameless_outline },
    { "own_caption_bounds", func_own_caption_bounds },
    { "shadow_edges", func_shadow_edges },
    { "prop_damage", func_prop_damage },
    { "pointer_image", func_pointer_image },
    { "glass_tint", func_glass_tint },
    { "remote_materials", func_remote_materials },
    { "scene_cache", func_scene_cache },
    { "screen_reads", func_screen_reads },
    { "material_key", func_material_key },
    { "theme_glass", func_theme_glass },
    { "theme_tint", func_theme_tint },
    { "wallpaper_dim", func_wallpaper_dim },
    { "vblank_clock", func_vblank_clock },
    { "window_shadow", func_window_shadow },
    { "window_thread", func_window_thread },
    { "progressive_blur", func_progressive_blur },
    { "glass_adaptive", func_glass_adaptive },
    { "glass_edge", func_glass_edge },
    { "window_region", func_window_region },
    { "dwm_restart", func_dwm_restart },
    { "dwm_restart_content", func_dwm_restart_content },
    { "dwm_second", func_dwm_second },
    { "screen_reads_restart", func_screen_reads_restart },
    { "dx_client_extent", func_dx_client_extent },
    { 0, 0 }
};
