/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What wine/test.h imports, for a test that includes the source of an API test: ok() counts in winetest_failures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _HOSTAPITEST_H
#define _HOSTAPITEST_H

#include <hostcheck.h>

int winetest_debug, winetest_time, winetest_start_time, winetest_last_time, winetest_interactive;
int winetest_report_flaky, winetest_report_success, winetest_platform_is_wine, winetest_color;
int winetest_mute_threshold = 42;
const char *winetest_platform = "windows";
LONG winetest_successes, winetest_failures, winetest_flaky_failures, winetest_skipped, winetest_todo_successes;
LONG winetest_todo_failures, winetest_muted_traces, winetest_muted_skipped, winetest_muted_todo_successes;

struct winetest_thread_data *
winetest_get_thread_data(void)
{
    static struct winetest_thread_data Data;

    if (!Data.str_pos)
        Data.str_pos = Data.strings;
    return &Data;
}

void winetest_print_lock(void) { }
void winetest_print_unlock(void) { }
int winetest_vprintf(const char *Format, va_list Arguments) { return 0; }
int winetest_get_time(void) { return 0; }

#endif
