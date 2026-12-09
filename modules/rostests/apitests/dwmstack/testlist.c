
/*
 * PROJECT:     LiberNT API tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DWM stack API-test registration
 */

#define STANDALONE
#include <apitest.h>

extern void func_background_effect(void);
extern void func_dwmstack(void);
extern void func_dwm_restart(void);
extern void func_caption_cache(void);
extern void func_client_format(void);
extern void func_composition_effects(void);
extern void func_composition_info(void);
extern void func_dcomp_detach(void);
extern void func_destroy_frames(void);
extern void func_event_poll(void);
extern void func_fallback_visibility(void);
extern void func_gpu_prepare(void);
extern void func_frame_buttons(void);
extern void func_frame_outline(void);
extern void func_gpu_retry(void);
extern void func_idle_cost(void);
extern void func_motion_cost(void);
extern void func_opaque_layers(void);
extern void func_present_cost(void);
extern void func_idle_update(void);
extern void func_mode_switch(void);
extern void func_monitor_power(void);
extern void func_own_caption_bounds(void);
extern void func_pointer_image(void);
extern void func_remote_materials(void);
extern void func_resize_frames(void);
extern void func_scene_cache(void);

const struct test winetest_testlist[] =
{
    { "background_effect", func_background_effect },
    { "dwmstack", func_dwmstack },
    { "caption_cache", func_caption_cache },
    { "client_format", func_client_format },
    { "composition_effects", func_composition_effects },
    { "composition_info", func_composition_info },
    { "dcomp_detach", func_dcomp_detach },
    { "destroy_frames", func_destroy_frames },
    { "event_poll", func_event_poll },
    { "fallback_visibility", func_fallback_visibility },
    { "gpu_prepare", func_gpu_prepare },
    { "frame_buttons", func_frame_buttons },
    { "frame_outline", func_frame_outline },
    { "gpu_retry", func_gpu_retry },
    { "idle_cost", func_idle_cost },
    { "motion_cost", func_motion_cost },
    { "opaque_layers", func_opaque_layers },
    { "present_cost", func_present_cost },
    { "idle_update", func_idle_update },
    { "mode_switch", func_mode_switch },
    { "monitor_power", func_monitor_power },
    { "own_caption_bounds", func_own_caption_bounds },
    { "pointer_image", func_pointer_image },
    { "remote_materials", func_remote_materials },
    { "resize_frames", func_resize_frames },
    { "scene_cache", func_scene_cache },
    { "dwm_restart", func_dwm_restart },
    { 0, 0 }
};
