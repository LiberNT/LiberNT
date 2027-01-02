/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Which processes see the light system colors, and the calls the theme engine reads and sets them with
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "user_private.h"
#include <libernt/colorscheme.h>
#include <libernt/lntspi.h>
#include <w32kshared.h>
#include "lightcolors.h"
#include "../w32kclient/w32kclientp.h"

static BOOL gfOutsideWindowsFolder;
static LONG gfLightColors;

static
BOOL
IsUnderFolder(
    PCWSTR Image,
    PCWSTR Folder,
    UINT Length)
{
    return Length != 0 && !wcsnicmp(Image, Folder, Length) && Image[Length] == L'\\';
}

/* Windows' own programs follow the color mode themselves; Explorer and the other programs right in the Windows folder count */
static
BOOL
IsOutsideWindowsFolder(void)
{
    static const WCHAR Settings[] = L"ImmersiveControlPanel\\";
    WCHAR Windows[MAX_PATH + 1], Folder[MAX_PATH], Image[MAX_PATH];
    DWORD Size = ARRAY_SIZE(Image);
    PCWSTR Relative;
    UINT Length;

    Length = GetSystemWindowsDirectoryW(Windows, MAX_PATH);
    if (Length == 0 || Length >= MAX_PATH)
        return FALSE;
    if (Windows[Length - 1] != L'\\')
    {
        Windows[Length++] = L'\\';
        Windows[Length] = 0;
    }
    if (!QueryFullProcessImageNameW(GetCurrentProcess(), 0, Image, &Size) &&
        !GetModuleFileNameW(NULL, Image, ARRAY_SIZE(Image)))
    {
        return FALSE;
    }
    if (wcsnicmp(Image, Windows, Length))
        return TRUE;
    Relative = Image + Length;
    if (!wcschr(Relative, L'\\'))
        return FALSE;

    Length = GetSystemDirectoryW(Folder, ARRAY_SIZE(Folder));
    if (Length < ARRAY_SIZE(Folder) && IsUnderFolder(Image, Folder, Length))
        return FALSE;
    Length = GetSystemWow64DirectoryW(Folder, ARRAY_SIZE(Folder));
    if (Length < ARRAY_SIZE(Folder) && IsUnderFolder(Image, Folder, Length))
        return FALSE;
    return wcsnicmp(Relative, Settings, ARRAY_SIZE(Settings) - 1) != 0;
}

/* TRUE when the colors of this process changed */
BOOL
WINAPI
UserSetLightColorScheme(
    BOOL Light)
{
    Light = gfOutsideWindowsFolder || Light;
    if (ReadNoFence(&gfLightColors) == Light || !W32kClientUseLightColors(Light))
        return FALSE;
    return InterlockedExchange(&gfLightColors, Light) != Light;
}

BOOL
WINAPI
UserUsesLightColors(void)
{
    return ReadNoFence(&gfLightColors) != FALSE;
}

void
LightColorsProcessAttach(void)
{
    /* The Windows subsystem process draws in the system colors, and has no settings of a user to read */
    if (GetModuleHandleW(L"csrsrv.dll"))
        return;
    gfOutsideWindowsFolder = IsOutsideWindowsFolder();
    UserSetLightColorScheme(DwmSettingsReadColorScheme() == DWM_COLOR_SCHEME_LIGHT);
}

static
BOOL
SetLightColorTable(
    INT Count,
    const INT *Indices,
    const COLORREF *Colors)
{
    LNTSYSTEMCOLORS Table = { sizeof(Table) };
    INT Index;

    if (Count < 0 || Count > LNT_SYSTEM_COLORS || !Indices || !Colors)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    for (Index = 0; Index < Count; Index++)
    {
        if (Indices[Index] < 0 || Indices[Index] >= LNT_SYSTEM_COLORS)
            continue;
        Table.uMask |= 1u << Indices[Index];
        Table.crColors[Indices[Index]] = Colors[Index];
    }
    return NtUserSystemParametersInfo(SPI_SETLNTLIGHTCOLORS, 0, &Table, 0);
}

/* A program that sees the light colors changes them together with the system colors */
BOOL
SetSystemColorTable(
    INT Count,
    const INT *Indices,
    const COLORREF *Colors)
{
    if (gfOutsideWindowsFolder && Count > 0 && Count <= LNT_SYSTEM_COLORS && Indices && Colors)
        SetLightColorTable(Count, Indices, Colors);
    return NtUserSetSysColors(Count, Indices, Colors, 0);
}

BOOL
WINAPI
UserSetSysColorTable(
    BOOL Defaults,
    INT Count,
    const INT *Indices,
    const COLORREF *Colors)
{
    if (!Defaults)
        return NtUserSetSysColors(Count, Indices, Colors, 0);
    return SetLightColorTable(Count, Indices, Colors);
}

BOOL
WINAPI
UserGetSysColorTable(
    BOOL Defaults,
    INT Count,
    COLORREF *Colors)
{
    LNTSYSTEMCOLORS Table = { sizeof(Table) };

    if (!Colors || Count < 0 || Count > LNT_SYSTEM_COLORS)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!NtUserSystemParametersInfo(Defaults ? SPI_GETLNTLIGHTCOLORS : SPI_GETLNTSYSTEMCOLORS, 0, &Table, 0))
        return FALSE;
    memcpy(Colors, Table.crColors, Count * sizeof(*Colors));
    return TRUE;
}
