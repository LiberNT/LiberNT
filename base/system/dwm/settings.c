/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Persistent GPU effect preferences and compositor-thread reload
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "settings.h"
#include <libernt/dwmframe.h>
#include <libernt/desktoppeek.h>

static const struct
{
    DWORD Effect;
    const WCHAR *Name;
} DwmPreferences[] =
{
    {DWM_EFFECT_SHADOWS, L"EnableShadows"},
    {DWM_EFFECT_BLUR, L"EnableBlur"},
    {DWM_EFFECT_ACRYLIC, L"EnableAcrylic"},
    {DWM_EFFECT_CONTENT_BLUR, L"EnableContentBlur"}
};

static LONG
DwmSettingsWriteValue(const WCHAR *Name, DWORD Value)
{
    HKEY Key;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, DWM_SETTINGS_KEY, 0, NULL, 0,
                            KEY_SET_VALUE, NULL, &Key, NULL);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegSetValueExW(Key, Name, 0, REG_DWORD,
                           (const BYTE *)&Value, sizeof(Value));
    RegCloseKey(Key);
    return Error;
}

LONG
DwmSettingsRead(DWORD *Effects)
{
    ANIMATIONINFO Animation = {sizeof(Animation)};
    DWORD Transparency, Size = sizeof(Transparency);
    HKEY Key;
    LONG Error;
    UINT Index;

    *Effects = DWM_EFFECT_ALL;
    if (!SystemParametersInfoW(SPI_GETANIMATION, sizeof(Animation), &Animation, 0))
        return ERROR_READ_FAULT;
    if (!Animation.iMinAnimate)
        *Effects &= ~DWM_EFFECT_ANIMATIONS;
    if (RegGetValueW(HKEY_CURRENT_USER, DWM_PERSONALIZE_KEY, L"EnableTransparency", RRF_RT_REG_DWORD,
                     NULL, &Transparency, &Size) == ERROR_SUCCESS && Transparency == 0)
    {
        *Effects &= ~(DWM_EFFECT_BLUR | DWM_EFFECT_ACRYLIC);
    }

    Error = RegOpenKeyExW(HKEY_CURRENT_USER, DWM_SETTINGS_KEY, 0, KEY_QUERY_VALUE, &Key);
    if (Error == ERROR_FILE_NOT_FOUND)
        return ERROR_SUCCESS;
    if (Error != ERROR_SUCCESS)
        return Error;

    for (Index = 0; Index < ARRAYSIZE(DwmPreferences); ++Index)
    {
        DWORD Value, Type, Size = sizeof(Value);
        Error = RegQueryValueExW(Key, DwmPreferences[Index].Name, NULL, &Type, (BYTE *)&Value, &Size);
        if (Error == ERROR_FILE_NOT_FOUND)
            continue;
        if (Error != ERROR_SUCCESS)
            break;
        if (Type != REG_DWORD || Size != sizeof(Value))
        {
            Error = ERROR_DATATYPE_MISMATCH;
            break;
        }
        if (Value == 0)
            *Effects &= ~DwmPreferences[Index].Effect;
    }
    RegCloseKey(Key);
    return Error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : Error;
}

LONG
DwmSettingsWrite(DWORD Effect, BOOL Enabled)
{
    LONG Error;
    UINT Index;

    if (Effect == DWM_EFFECT_ANIMATIONS)
    {
        ANIMATIONINFO Animation = {sizeof(Animation), !!Enabled};
        if (!SystemParametersInfoW(SPI_SETANIMATION, sizeof(Animation), &Animation, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE))
        {
            Error = GetLastError();
            return Error != ERROR_SUCCESS ? Error : ERROR_WRITE_FAULT;
        }
        return ERROR_SUCCESS;
    }

    for (Index = 0; Index < ARRAYSIZE(DwmPreferences); ++Index)
    {
        if (DwmPreferences[Index].Effect == Effect)
            break;
    }
    if (Index == ARRAYSIZE(DwmPreferences))
        return ERROR_INVALID_PARAMETER;

    return DwmSettingsWriteValue(DwmPreferences[Index].Name, !!Enabled);
}

static BOOL
DwmDesktopPeekActive(HWND Button)
{
    DWORD ShellPid = 0, ButtonPid = 0;
    HWND Desktop = GetShellWindow();
    HWND Taskbar;
    POINT Point;
    WCHAR ClassName[48];

    if (!Button || !Desktop || GetPropW(Button, DWM_PROP_PEEK_DESKTOP) != Desktop ||
        !GetWindowThreadProcessId(Desktop, &ShellPid) ||
        !GetWindowThreadProcessId(Button, &ButtonPid) || ShellPid != ButtonPid ||
        !GetClassNameW(Button, ClassName, ARRAYSIZE(ClassName)) ||
        lstrcmpW(ClassName, L"TrayShowDesktopButtonWClass") != 0)
        return FALSE;
    Taskbar = GetAncestor(Button, GA_ROOT);
    return Taskbar && GetClassNameW(Taskbar, ClassName, ARRAYSIZE(ClassName)) &&
           !lstrcmpW(ClassName, L"Shell_TrayWnd") && GetCursorPos(&Point) &&
           DwmDesktopButtonContains(Button, Taskbar, Point);
}

BOOL
DwmSettingsUpdatePeek(DWM_SETTINGS *Settings)
{
    BOOL Active = Settings->PeekButton && !Settings->Remote &&
                  Settings->GpuActive && Settings->GpuActive() &&
                  DwmDesktopPeekActive(Settings->PeekButton);

    if (!Active)
        Settings->PeekButton = NULL;
    if (Settings->Peeking == Active)
        return FALSE;
    Settings->Peeking = Active;
    return TRUE;
}

static LRESULT CALLBACK
DwmSettingsWindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    DWM_SETTINGS *Settings = (DWM_SETTINGS *)GetWindowLongPtrW(Window, GWLP_USERDATA);
    DWORD Effects;
    LONG Error = ERROR_SUCCESS;

    if (Message == WM_NCCREATE)
    {
        Settings = (DWM_SETTINGS *)((CREATESTRUCTW *)LParam)->lpCreateParams;
        SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Settings);
        return TRUE;
    }
    if (Settings && Message == DWM_SETTINGS_PEEK)
    {
        HWND Button = (HWND)WParam;

        if (Settings->PeekButton == Button || DwmDesktopPeekActive(Button))
            Settings->PeekButton = Button;
        return 0;
    }
    if (Settings && Message == WM_THEMECHANGED)
    {
        Settings->Changed = TRUE;
        return 0;
    }
    if (Settings != NULL && (Message == WM_SETTINGCHANGE || Message == DWM_SETTINGS_QUERY))
    {
        if (Message == WM_SETTINGCHANGE)
        {
            Error = DwmSettingsRead(&Effects);
            if (Error == ERROR_SUCCESS)
            {
                Settings->Effects = Effects;
                Settings->Changed = TRUE;
            }
            else
            {
                Settings->Changed = TRUE;
            }
        }
        return DWM_SETTINGS_REPLY | Settings->Effects |
               (Settings->GpuActive() ? DWM_SETTINGS_GPU : 0) |
               (Error != ERROR_SUCCESS ? DWM_SETTINGS_ERROR : 0);
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

HWND
DwmSettingsCreateWindow(HINSTANCE Instance, DWM_SETTINGS *Settings)
{
    WNDCLASSW Class = {0};

    Class.lpfnWndProc = DwmSettingsWindowProc;
    Class.hInstance = Instance;
    Class.lpszClassName = DWM_SETTINGS_CLASS;
    if (!RegisterClassW(&Class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return NULL;
    return CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, DWM_SETTINGS_CLASS, NULL, WS_POPUP,
                           0, 0, 0, 0, NULL, NULL, Instance, Settings);
}

void
DwmSettingsUpdateRemote(DWM_SETTINGS *Settings)
{
    BOOL Remote = GetSystemMetrics(SM_REMOTESESSION) != 0;

    if (Remote == Settings->Remote)
        return;
    Settings->Remote = Remote;
    Settings->Changed = TRUE;
}

void
DwmSettingsApplyWindow(const DWM_SETTINGS *Settings, DWM_WIN *Window)
{
    DWORD Blur = DWM_EFFECT_BLUR;
    DWORD Effects = Settings->Effects;

    if (Settings->Peeking && !Settings->Remote && (Window->ChromeFlags & DWM_CHROME_PEEK_ELIGIBLE))
    {
        ULONG Alpha = (Window->LayerFlags & DWM_LWA_ALPHA) ? min(Window->Alpha, 255u) : 255u;

        Window->ChromeFlags = DWM_CHROME_PEEK | DWM_CHROME_HAS_BORDER;
        Window->BorderColor = RGB(240,249,255);
        Window->Alpha = (Alpha * 159 + 127) / 255;
        Window->LayerFlags = (Window->LayerFlags & ~DWM_WINDOW_NC_SHADOW) | DWM_LWA_ALPHA;
        Window->BlurFlags = DWM_BLUR_DISABLE_FILTER;
        Window->BlurRectCount = 0;
        Window->CaptionState = 0;
        Window->BackdropType = DWM_BACKDROP_NONE;
        return;
    }
    if (Settings->Remote)
    {
        /* Keep the material region so extended frames receive the solid fallback. */
        Effects &= ~(DWM_EFFECT_BLUR | DWM_EFFECT_ACRYLIC | DWM_EFFECT_CONTENT_BLUR);
    }
    if (!(Effects & DWM_EFFECT_SHADOWS))
        Window->LayerFlags &= ~DWM_WINDOW_NC_SHADOW;
    if (Window->ContentBackdrop &&
        Window->BackdropRegion == DWM_BACKDROP_REGION_WINDOW)
    {
        if (Effects & DWM_EFFECT_CONTENT_BLUR)
            Blur = DWM_EFFECT_CONTENT_BLUR;
        else
            Window->BackdropRegion = DWM_BACKDROP_REGION_NONCLIENT;
    }
    Window->BlurFlags &= ~DWM_BLUR_DISABLE_FILTER;
    if (!(Effects & Blur) ||
        !(Effects & DWM_EFFECT_ACRYLIC))
    {
        /* DWM_BLUR_ENABLE also marks textures with meaningful pixel alpha.
         * Suppress filtering regions without changing that blending rule. */
        Window->BlurFlags &= ~DWM_BLUR_REGION_ENTIRE_WINDOW;
        Window->BlurFlags |= DWM_BLUR_DISABLE_FILTER;
        Window->BlurRectCount = 0;
    }
    if (!(Effects & DWM_EFFECT_ACRYLIC) && Window->BackdropType == DWM_BACKDROP_TRANSIENT)
    {
        Window->BlurFlags |= DWM_BLUR_DISABLE_FILTER;
    }
}
