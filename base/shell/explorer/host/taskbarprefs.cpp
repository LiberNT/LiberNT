/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Taskbar preferences the Settings app writes and the taskbar placement
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define EXPLORER_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer"
#define ADVANCED_KEY EXPLORER_KEY L"\\Advanced"
/* TODO: StuckRects3, the key Windows 11 keeps the taskbar placement in */
#define PLACEMENT_KEY EXPLORER_KEY L"\\StuckRects2"

TaskbarSettings g_TaskbarSettings;

static BOOL
ReadPreference(LPCWSTR Key, LPCWSTR Name, BOOL Fallback)
{
    DWORD Data, Size = sizeof(Data);

    if (RegGetValueW(HKEY_CURRENT_USER, Key, Name, RRF_RT_REG_DWORD, NULL, &Data, &Size) != ERROR_SUCCESS)
        return Fallback;
    return Data != 0;
}

static VOID
DefaultPlacement(TASKBAR_PLACEMENT *Placement)
{
    ZeroMemory(Placement, sizeof(*Placement));
    Placement->cbSize = sizeof(*Placement);
    Placement->StaysOnTop = TRUE;
    Placement->Position = ABE_BOTTOM;
}

BOOL
TaskbarSettings::Load()
{
    TASKBAR_PLACEMENT Stored;
    DWORD Size = sizeof(Stored);

    Locked = TRUE;
    DateFirst = FALSE;
    GroupButtons = ReadPreference(ADVANCED_KEY, L"TaskbarGlomming", FALSE);
    SmallButtons = ReadPreference(ADVANCED_KEY, L"TaskbarSmallIcons", TRUE);
    ClockSeconds = ReadPreference(ADVANCED_KEY, L"ShowSeconds", FALSE);
    DesktopButton = ReadPreference(ADVANCED_KEY, L"TaskbarSd", TRUE);
    HideIdleIcons = ReadPreference(EXPLORER_KEY, L"EnableAutotray", TRUE);

    if (RegGetValueW(HKEY_CURRENT_USER, PLACEMENT_KEY, L"Settings", RRF_RT_REG_BINARY, NULL, &Stored, &Size) !=
            ERROR_SUCCESS ||
        Size != sizeof(Stored) || Stored.cbSize != sizeof(Stored) || Stored.Position > ABE_BOTTOM)
    {
        DefaultPlacement(&Stored);
    }
    Placement = Stored;
    return TRUE;
}

BOOL
TaskbarSettings::Save()
{
    Placement.cbSize = sizeof(Placement);
    ASSERT(Placement.Position <= ABE_BOTTOM);
    return RegSetKeyValueW(HKEY_CURRENT_USER, PLACEMENT_KEY, L"Settings", REG_BINARY, &Placement, sizeof(Placement)) == ERROR_SUCCESS;
}
