/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private declarations of the client side of the window manager calls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

const W32K_USER_HANDLE_ENTRY *W32kClientWindowEntry(HWND Window);
const W32K_USER_SYSTEM_INFO *W32kClientSystemInfo(VOID);
const W32K_WINDOW_VIEW *W32kClientWindowView(HWND Window);
const W32K_MENU_VIEW *W32kClientMenuView(HMENU Menu);
SHORT WINAPI W32kClientGetKeyState(INT Vk);
SHORT WINAPI W32kClientGetAsyncKeyState(INT Vk);
HANDLE WINAPI NtUserCreateEmptyCursorObject(BOOL IsIcon);
BOOL W32kClientUseLightColors(BOOL Light);
HWND W32kClientDesktopWindow(ULONG Which);
ULONG_PTR W32kClientSetMdiInfo(HWND Window, ULONG_PTR Info);
ULONG_PTR W32kClientGetControlData(HWND Window, ULONG Index);
BOOL W32kClientIsListBox(HWND Window);
ULONG_PTR W32kClientSetControlData(HWND Window, ULONG Index, ULONG_PTR Value);
ULONG_PTR W32kClientCallHwnd(HWND Window, DWORD Code, PBOOL Handled);
ULONG_PTR W32kClientCallHwndParam(HWND Window, DWORD_PTR Parameter, DWORD Code, PBOOL Handled);
ULONG W32kClientProcessDpiContext(VOID);
VOID W32kClientProcessDpiChanged(VOID);
ULONG W32kClientVirtualDpi(VOID);
ULONG W32kClientMonitorFromRect(const RECT *Rect, DWORD Flags);
