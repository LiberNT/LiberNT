/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Light or dark color scheme and shell material shared by every themed component
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <winreg.h>

#define REACTOS_DWM_SETTINGS_KEY L"Software\\ReactOS\\DWM"
#define REACTOS_PERSONALIZE_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"

#define REACTOS_DWM_COLOR_SCHEME L"ColorScheme"
#define DWM_NOTIFICATION_CLASS L"LiberNT.Dwm.Notification"

#define DWM_COLOR_SCHEME_LIGHT 0u
#define DWM_COLOR_SCHEME_DARK  1u

#define UXTHEME_PROP_STABLE_DARK_FRAME L"LiberNT.Settings.StableDarkFrame"

#define DWM_SHELL_MATERIAL_APP(Scheme) \
    ((Scheme) == DWM_COLOR_SCHEME_LIGHT ? L"TaskbarLight" : L"Taskbar")
#define DWM_SHELL_MATERIAL(Scheme) \
    ((Scheme) == DWM_COLOR_SCHEME_LIGHT ? L"TaskbarLight::Liquid" : L"Taskbar::Liquid")

static __inline BOOL
DwmSettingsQueryDword(LPCWSTR KeyName, LPCWSTR ValueName, DWORD *Value)
{
    HKEY Key;
    DWORD Type, Size = sizeof(*Value);
    LONG Error;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, KeyName, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return FALSE;
    Error = RegQueryValueExW(Key, ValueName, NULL, &Type, (BYTE *)Value, &Size);
    RegCloseKey(Key);
    return Error == ERROR_SUCCESS && Type == REG_DWORD && Size == sizeof(*Value);
}

static __inline DWORD
DwmSettingsReadColorScheme(void)
{
    DWORD Value;

    if (DwmSettingsQueryDword(REACTOS_PERSONALIZE_KEY, L"SystemUsesLightTheme", &Value))
        return Value ? DWM_COLOR_SCHEME_LIGHT : DWM_COLOR_SCHEME_DARK;
    if (DwmSettingsQueryDword(REACTOS_DWM_SETTINGS_KEY, REACTOS_DWM_COLOR_SCHEME, &Value) &&
        Value <= DWM_COLOR_SCHEME_DARK)
        return Value;
    return DWM_COLOR_SCHEME_DARK;
}

static __inline LONG
DwmSettingsSetDword(LPCWSTR KeyName, LPCWSTR ValueName, DWORD Value)
{
    HKEY Key;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, KeyName, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegSetValueExW(Key, ValueName, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
    RegCloseKey(Key);
    return Error;
}

static __inline LONG
DwmSettingsWriteColorScheme(DWORD Scheme)
{
    DWORD Light = Scheme == DWM_COLOR_SCHEME_LIGHT;
    LONG Error;

    if (Scheme > DWM_COLOR_SCHEME_DARK)
        return ERROR_INVALID_PARAMETER;
    Error = DwmSettingsSetDword(REACTOS_PERSONALIZE_KEY, L"AppsUseLightTheme", Light);
    if (Error == ERROR_SUCCESS)
        Error = DwmSettingsSetDword(REACTOS_PERSONALIZE_KEY, L"SystemUsesLightTheme", Light);
    if (Error == ERROR_SUCCESS)
        Error = DwmSettingsSetDword(REACTOS_DWM_SETTINGS_KEY, REACTOS_DWM_COLOR_SCHEME, Scheme);
    return Error;
}

static __inline void
DwmSettingsNotifyThemeChange(void)
{
    HWND Dwm = FindWindowW(DWM_NOTIFICATION_CLASS, NULL);

    if (Dwm)
        SendMessageTimeoutW(Dwm, WM_THEMECHANGED, 0, 0, SMTO_ABORTIFHUNG, 2000, NULL);
}

/* Every program keeps its old mode until it gets WM_SETTINGCHANGE, and SendNotifyMessage refuses messages with a pointer.
   A program that does not answer holds the caller up, so a window of another thread gets at most DWM_BROADCAST_WINDOW_MS
   for both of its messages together, and all of them at most DWM_BROADCAST_TOTAL_MS: windows that are still busy then
   keep their old mode. The other windows of a thread that used up its time are skipped, as they would wait behind it.
   A send to a window of the calling thread calls its procedure directly and has no timeout. Those windows are told
   after the others and are not part of either limit. */
#define DWM_BROADCAST_WINDOW_MS 500
#define DWM_BROADCAST_TOTAL_MS  2000
#define DWM_BROADCAST_SKIPPED   16

typedef struct _DWM_BROADCAST
{
    ULONGLONG Deadline;
    DWORD Skipped[DWM_BROADCAST_SKIPPED];
    UINT SkippedCount;
} DWM_BROADCAST;

/* The time left until Limit, or 0 when it has passed */
static __inline DWORD
DwmSettingsTimeLeft(ULONGLONG Limit)
{
    const ULONGLONG Now = GetTickCount64();

    return Now >= Limit ? 0 : (DWORD)(Limit - Now);
}

static __inline BOOL CALLBACK
DwmSettingsTellWindow(HWND Window, LPARAM Param)
{
    DWM_BROADCAST *Broadcast = (DWM_BROADCAST *)Param;
    const ULONGLONG Own = GetTickCount64() + DWM_BROADCAST_WINDOW_MS;
    const ULONGLONG Limit = Own < Broadcast->Deadline ? Own : Broadcast->Deadline;
    const DWORD Thread = GetWindowThreadProcessId(Window, NULL);
    const LPCWSTR Areas[] = { L"ImmersiveColorSet", REACTOS_DWM_SETTINGS_KEY };
    DWORD_PTR Result;
    DWORD Wait;
    UINT i;

    if (!DwmSettingsTimeLeft(Limit))
        return FALSE;
    if (Thread == GetCurrentThreadId())
        return TRUE;
    for (i = 0; i < Broadcast->SkippedCount; i++)
    {
        if (Broadcast->Skipped[i] == Thread)
            return TRUE;
    }
    for (i = 0; i < ARRAYSIZE(Areas); i++)
    {
        /* The first message may have used most of the time: the second gets what is left under both limits */
        Wait = DwmSettingsTimeLeft(Limit);
        if (!Wait)
            break;
        SetLastError(ERROR_SUCCESS);
        if (SendMessageTimeoutW(Window, WM_SETTINGCHANGE, 0, (LPARAM)Areas[i], SMTO_ABORTIFHUNG, Wait, &Result))
            continue;
        /* A send that fails at once, as for a window that is gone, says nothing about the thread's other windows */
        if (GetLastError() != ERROR_TIMEOUT && DwmSettingsTimeLeft(Limit))
            return TRUE;
        break;
    }
    if (i < ARRAYSIZE(Areas) && Broadcast->SkippedCount < DWM_BROADCAST_SKIPPED)
        Broadcast->Skipped[Broadcast->SkippedCount++] = Thread;
    return TRUE;
}

static __inline BOOL CALLBACK
DwmSettingsTellOwnWindow(HWND Window, LPARAM Param)
{
    UNREFERENCED_PARAMETER(Param);
    SendMessageW(Window, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet");
    SendMessageW(Window, WM_SETTINGCHANGE, 0, (LPARAM)REACTOS_DWM_SETTINGS_KEY);
    return TRUE;
}

static __inline void
DwmSettingsBroadcastColorScheme(void)
{
    DWM_BROADCAST Broadcast = { GetTickCount64() + DWM_BROADCAST_TOTAL_MS };

    EnumWindows(DwmSettingsTellWindow, (LPARAM)&Broadcast);
    EnumThreadWindows(GetCurrentThreadId(), DwmSettingsTellOwnWindow, 0);
}
