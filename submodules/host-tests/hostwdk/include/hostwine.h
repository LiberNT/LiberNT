/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The debug channel functions of user mode sources that trace through wine/debug.h: every channel is off
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _HOSTWINE_H
#define _HOSTWINE_H

#include <wine/debug.h>
#include <hostcheck.h>

#define HOST_WEAK __attribute__((weak))
#ifdef __cplusplus
extern "C" {
#endif
HOST_WEAK unsigned char __wine_dbg_get_channel_flags(struct __wine_debug_channel *Channel) { return 0; }
HOST_WEAK int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
HOST_WEAK const char *wine_dbgstr_an(const char *String, int Count) { return ""; }
HOST_WEAK const char *wine_dbgstr_wn(const WCHAR *String, int Count) { return ""; }
HOST_WEAK const char *wine_dbg_sprintf(const char *Format, ...) { return ""; }
#ifdef __cplusplus
}
#endif

#endif
