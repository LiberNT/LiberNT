/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Private declarations of the calls a thread makes to its own windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

struct win_proc_params;
BOOL resolve_window_proc(struct win_proc_params *Params);
BOOL W32kClientOwnWindowParams(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam, BOOL Ansi, ULONG Mapping,
                               struct win_proc_params *Params);
BOOL W32kClientCallProcParams(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam, BOOL Ansi,
                              struct win_proc_params *Params);
ULONG_PTR W32kClientGetControlData(HWND Window, ULONG Index);
BOOL W32kClientIsListBox(HWND Window);
ULONG_PTR W32kClientSetControlData(HWND Window, ULONG Index, ULONG_PTR Value);
