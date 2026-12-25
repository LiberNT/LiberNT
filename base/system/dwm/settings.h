/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private live settings contract with the desktop settings panel
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#pragma once

#include <windows.h>
#include <libernt/dwmsettings.h>

#define DWM_SETTINGS_KEY REACTOS_DWM_SETTINGS_KEY
#define DWM_SETTINGS_CLASS L"LiberNT.Dwm.Settings"
#define DWM_PERSONALIZE_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"
#define DWM_SETTINGS_QUERY (WM_USER + 1)

#define DWM_EFFECT_ANIMATIONS 0x01u
#define DWM_EFFECT_SHADOWS    0x02u
#define DWM_EFFECT_BLUR       0x04u
#define DWM_EFFECT_ACRYLIC    0x08u
#define DWM_EFFECT_CONTENT_BLUR 0x10u
#define DWM_EFFECT_HIDE_REMOTE_DRAG_SHADOW 0x20u
#define DWM_EFFECT_DEFAULTS   0x1fu
#define DWM_EFFECT_ALL        (DWM_EFFECT_DEFAULTS | DWM_EFFECT_HIDE_REMOTE_DRAG_SHADOW)

/* Scalar replies from our message-only window, not a Windows DWM ABI.
 * WM_SETTINGCHANGE reloads preferences; QUERY only reports current state. */
#define DWM_SETTINGS_REPLY   0x44570000u
#define DWM_SETTINGS_GPU     0x00000100u
#define DWM_SETTINGS_ERROR   0x00000200u

typedef struct _DWM_SETTINGS
{
    DWORD Effects;
    volatile LONG Changed;
    BOOL (*GpuActive)(void);
    BOOL Remote;
    DWORD Thread;
} DWM_SETTINGS;

struct _DWM_WIN;

LONG DwmSettingsRead(DWORD *Effects);
LONG DwmSettingsWrite(DWORD Effect, BOOL Enabled);
HWND DwmSettingsCreateWindow(HINSTANCE Instance, DWM_SETTINGS *Settings);
void DwmSettingsUpdateRemote(DWM_SETTINGS *Settings);
void DwmSettingsUpdateBlurScale(DWM_SETTINGS *Settings);
void DwmSettingsApplyWindow(const DWM_SETTINGS *Settings, struct _DWM_WIN *Window);
