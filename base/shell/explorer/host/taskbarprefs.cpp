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

static DWORD
ReadGlomLevel(LPCWSTR Name)
{
    DWORD Data, Size = sizeof(Data);

    if (RegGetValueW(HKEY_CURRENT_USER, ADVANCED_KEY, Name, RRF_RT_REG_DWORD, NULL, &Data, &Size) == ERROR_SUCCESS &&
        Data <= TASKBAR_GLOM_NEVER)
    {
        return Data;
    }
    /* Profiles saved before TaskbarGlomLevel keep the choice they made with TaskbarGlomming */
    Size = sizeof(Data);
    if (RegGetValueW(HKEY_CURRENT_USER, ADVANCED_KEY, L"TaskbarGlomming", RRF_RT_REG_DWORD, NULL, &Data, &Size) ==
        ERROR_SUCCESS)
    {
        return Data ? TASKBAR_GLOM_ALWAYS : TASKBAR_GLOM_NEVER;
    }
    return TASKBAR_GLOM_ALWAYS;
}

static VOID
DefaultPlacement(TASKBAR_PLACEMENT *Placement)
{
    ZeroMemory(Placement, sizeof(*Placement));
    Placement->cbSize = sizeof(*Placement);
    Placement->AlwaysOnTop = TRUE;
    Placement->Position = ABE_BOTTOM;
}

BOOL
TaskbarSettings::Load()
{
    TASKBAR_PLACEMENT Placement;
    DWORD Size = sizeof(Placement);

    bLock = TRUE;
    bPreferDate = FALSE;
    eCompactTrayIcons = TIM_Default;
    dwGlomLevel = ReadGlomLevel(L"TaskbarGlomLevel");
    dwMMGlomLevel = ReadGlomLevel(L"MMTaskbarGlomLevel");
    bSmallIcons = ReadPreference(ADVANCED_KEY, L"TaskbarSmallIcons", TRUE);
    bShowSeconds = ReadPreference(ADVANCED_KEY, L"ShowSeconds", FALSE);
    bShowDesktopButton = ReadPreference(ADVANCED_KEY, L"TaskbarSd", TRUE);
    bHideInactiveIcons = ReadPreference(EXPLORER_KEY, L"EnableAutotray", TRUE);

    if (RegGetValueW(HKEY_CURRENT_USER, PLACEMENT_KEY, L"Settings", RRF_RT_REG_BINARY, NULL, &Placement, &Size) !=
            ERROR_SUCCESS ||
        Size != sizeof(Placement) || Placement.cbSize != sizeof(Placement) || Placement.Position > ABE_BOTTOM)
    {
        DefaultPlacement(&Placement);
    }
    sr = Placement;
    return TRUE;
}

BOOL
TaskbarSettings::Save()
{
    sr.cbSize = sizeof(sr);
    ASSERT(sr.Position <= ABE_BOTTOM);
    return RegSetKeyValueW(HKEY_CURRENT_USER, PLACEMENT_KEY, L"Settings", REG_BINARY, &sr, sizeof(sr)) == ERROR_SUCCESS;
}
