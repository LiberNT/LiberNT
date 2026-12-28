/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Task Manager 11 test list
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_battery(void);
extern void func_button_strip(void);
extern void func_explorer_restart(void);
extern void func_gpu_graph(void);
extern void func_gpu_list(void);
extern void func_hardware_text(void);
extern void func_launch(void);
extern void func_performance_layout(void);
extern void func_shell_restart(void);
extern void func_shortcuts(void);
extern void func_small_layout(void);
extern void func_small_screen(void);
extern void func_tray_icon(void);
extern void func_wheel_scroll(void);

const struct test winetest_testlist[] =
{
    { "battery", func_battery },
    { "button_strip", func_button_strip },
    { "explorer_restart", func_explorer_restart },
    { "gpu_graph", func_gpu_graph },
    { "gpu_list", func_gpu_list },
    { "hardware_text", func_hardware_text },
    { "launch", func_launch },
    { "performance_layout", func_performance_layout },
    { "shell_restart", func_shell_restart },
    { "shortcuts", func_shortcuts },
    { "small_layout", func_small_layout },
    { "small_screen", func_small_screen },
    { "tray_icon", func_tray_icon },
    { "wheel_scroll", func_wheel_scroll },
    { 0, 0 }
};
