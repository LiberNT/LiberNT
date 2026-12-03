
/*
 * PROJECT:     LiberNT API tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DWM stack API-test registration
 */

#define STANDALONE
#include <apitest.h>

extern void func_dwmstack(void);
extern void func_dwm_restart(void);
extern void func_caption_cache(void);
extern void func_client_format(void);
extern void func_event_poll(void);
extern void func_extended_caption_buttons(void);
extern void func_extended_frame_fill(void);
extern void func_gpu_retry(void);
extern void func_idle_cost(void);
extern void func_idle_update(void);
extern void func_mode_switch(void);
extern void func_monitor_power(void);
extern void func_own_caption_bounds(void);
extern void func_pointer_image(void);
extern void func_remote_materials(void);
extern void func_scene_cache(void);

const struct test winetest_testlist[] =
{
    { "dwmstack", func_dwmstack },
    { "caption_cache", func_caption_cache },
    { "client_format", func_client_format },
    { "event_poll", func_event_poll },
    { "extended_caption_buttons", func_extended_caption_buttons },
    { "extended_frame_fill", func_extended_frame_fill },
    { "gpu_retry", func_gpu_retry },
    { "idle_cost", func_idle_cost },
    { "idle_update", func_idle_update },
    { "mode_switch", func_mode_switch },
    { "monitor_power", func_monitor_power },
    { "own_caption_bounds", func_own_caption_bounds },
    { "pointer_image", func_pointer_image },
    { "remote_materials", func_remote_materials },
    { "scene_cache", func_scene_cache },
    { "dwm_restart", func_dwm_restart },
    { 0, 0 }
};
