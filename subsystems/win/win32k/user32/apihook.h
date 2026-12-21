/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The user API hook calls the rest of user32 makes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _USER_API_HOOK_CALL
{
    PVOID Post;
    ULONG_PTR Data;
} USER_API_HOOK_CALL, *PUSER_API_HOOK_CALL;

BOOL UserApiHookLoadModule(_In_ const WCHAR *Module, _In_ const WCHAR *Function);
BOOL UserApiHookDefWindowProc(_In_ HWND Window, _In_ UINT Message, _In_ WPARAM wParam, _In_ LPARAM lParam,
                              _In_ BOOL Unicode, _Out_ LRESULT *Result);
BOOL UserApiHookBeginProc(_Out_ PUSER_API_HOOK_CALL Call, _In_ BOOL Dialog, _In_ HWND Window, _In_ UINT Message,
                          _In_ WPARAM wParam, _In_ LPARAM lParam, _Inout_ LRESULT *Result);
VOID UserApiHookEndProc(_Inout_ PUSER_API_HOOK_CALL Call, _In_ HWND Window, _In_ UINT Message, _In_ WPARAM wParam,
                        _In_ LPARAM lParam, _Inout_ LRESULT *Result);

LRESULT WINAPI RealDefWindowProcA(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam);
LRESULT WINAPI RealDefWindowProcW(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam);
BOOL WINAPI RealGetScrollInfo(HWND Window, INT Bar, LPSCROLLINFO Info);
BOOL WINAPI RealAdjustWindowRectEx(LPRECT Rect, DWORD Style, BOOL Menu, DWORD ExStyle);
INT WINAPI RealGetSystemMetrics(INT Index);
BOOL WINAPI RealSystemParametersInfoA(UINT Action, UINT Parameter, PVOID Buffer, UINT WinIni);
BOOL WINAPI RealSystemParametersInfoW(UINT Action, UINT Parameter, PVOID Buffer, UINT WinIni);
BOOL WINAPI RealDrawFrameControl(HDC Dc, LPRECT Rect, UINT Type, UINT State);
