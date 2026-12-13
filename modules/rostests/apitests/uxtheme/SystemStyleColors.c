/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a program outside the Windows folder switching the visual style keeps the light colors
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>

typedef BOOL(WINAPI *PFN_GET_TABLE)(BOOL, INT, COLORREF *);
typedef BOOL(WINAPI *PFN_SET_TABLE)(BOOL, INT, const INT *, const COLORREF *);
typedef HRESULT(WINAPI *PFN_SET_STYLE)(PCWSTR, PCWSTR, PCWSTR, DWORD);

static BOOL
OutsideWindowsFolder(VOID)
{
    WCHAR Windows[MAX_PATH], Self[MAX_PATH];
    UINT Length = GetSystemWindowsDirectoryW(Windows, _countof(Windows));

    GetModuleFileNameW(NULL, Self, _countof(Self));
    return Length && CompareStringOrdinal(Self, min((INT)Length, lstrlenW(Self)), Windows, Length, TRUE) != CSTR_EQUAL;
}

/* Every program gets the live color for the window frames */
static BOOL
IsFrameColor(INT Index)
{
    switch (Index)
    {
        case COLOR_BACKGROUND:
        case COLOR_ACTIVECAPTION:
        case COLOR_INACTIVECAPTION:
        case COLOR_WINDOWFRAME:
        case COLOR_CAPTIONTEXT:
        case COLOR_ACTIVEBORDER:
        case COLOR_INACTIVEBORDER:
        case COLOR_INACTIVECAPTIONTEXT:
        case COLOR_GRADIENTACTIVECAPTION:
        case COLOR_GRADIENTINACTIVECAPTION:
            return TRUE;
    }
    return FALSE;
}

static VOID
CheckDefaults(PFN_GET_TABLE pGet, const COLORREF *Expected, PCWSTR When)
{
    COLORREF Colors[COLOR_MENUBAR + 1];

    ok(pGet(TRUE, _countof(Colors), Colors), "The light colors could not be read %ls\n", When);
    for (INT Index = 0; Index < _countof(Colors); Index++)
    {
        if (!IsFrameColor(Index))
            ok(Colors[Index] == Expected[Index], "Light color %d is %06lx instead of %06lx %ls\n", Index,
               Colors[Index], Expected[Index], When);
    }
}

START_TEST(SystemStyleColors)
{
    HMODULE User32 = GetModuleHandleW(L"user32.dll");
    PFN_GET_TABLE pGet = (PFN_GET_TABLE)GetProcAddress(User32, "UserGetSysColorTable");
    PFN_SET_TABLE pSet = (PFN_SET_TABLE)GetProcAddress(User32, "UserSetSysColorTable");
    PFN_SET_STYLE pSetStyle =
        (PFN_SET_STYLE)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"), MAKEINTRESOURCEA(65));
    COLORREF Live[COLOR_MENUBAR + 1], Defaults[COLOR_MENUBAR + 1], Classic[COLOR_MENUBAR + 1], Again[COLOR_MENUBAR + 1];
    WCHAR Path[MAX_PATH], Color[MAX_PATH], Size[MAX_PATH];
    INT Elements[COLOR_MENUBAR + 1];
    HTHEME Theme;

    if (!pGet || !pSet || !pSetStyle)
    {
        skip("The system keeps no separate light colors\n");
        return;
    }
    if (!IsThemeActive() || FAILED(GetCurrentThemeName(Path, _countof(Path), Color, _countof(Color), Size,
                                                       _countof(Size))))
    {
        skip("No visual style is active\n");
        return;
    }
    if (!OutsideWindowsFolder())
    {
        skip("The test runs from the Windows folder\n");
        return;
    }
    Theme = OpenThemeData(NULL, L"BUTTON");
    ok(Theme != NULL, "The theme library could not be started: %lu\n", GetLastError());
    if (Theme)
        CloseThemeData(Theme);
    for (INT Index = 0; Index < _countof(Elements); Index++)
        Elements[Index] = Index;
    ok(pGet(FALSE, _countof(Live), Live) && pGet(TRUE, _countof(Defaults), Defaults), "The colors could not be read\n");

    ok_hr(pSetStyle(NULL, NULL, NULL, 0), S_OK);
    CheckDefaults(pGet, Defaults, L"after the visual style was turned off");
    ok(pGet(FALSE, _countof(Classic), Classic), "The classic colors could not be read\n");
    ok_hr(pSetStyle(Path, Color, Size, 0), S_OK);
    CheckDefaults(pGet, Defaults, L"after the visual style was turned on again");

    ok_hr(pSetStyle(NULL, NULL, NULL, 0), S_OK);
    ok(pGet(FALSE, _countof(Again), Again), "The classic colors could not be read again\n");
    for (INT Index = 0; Index < _countof(Again); Index++)
        ok(Again[Index] == Classic[Index], "Classic color %d is %06lx instead of %06lx after a second switch\n", Index,
           Again[Index], Classic[Index]);
    ok_hr(pSetStyle(Path, Color, Size, 0), S_OK);

    pSet(FALSE, _countof(Live), Elements, Live);
    pSet(TRUE, _countof(Defaults), Elements, Defaults);
}
