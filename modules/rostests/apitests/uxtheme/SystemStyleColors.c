/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a program outside the Windows folder switching the visual style keeps the light colors
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <windows.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <uxtheme.h>

/* Only a process that hangs reaches this limit */
#define GUARD_TIME 60000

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
    BOOL Read = pGet(TRUE, _countof(Colors), Colors);

    ok(Read, "The light colors could not be read %ls\n", When);
    if (!Read)
        return;
    for (INT Index = 0; Index < _countof(Colors); Index++)
    {
        if (!IsFrameColor(Index))
            ok(Colors[Index] == Expected[Index], "Light color %d is %06lx instead of %06lx %ls\n", Index,
               Colors[Index], Expected[Index], When);
    }
}

static VOID
ReportColors(PCSTR Name)
{
    HANDLE Section = OpenFileMappingA(FILE_MAP_WRITE, FALSE, Name);
    COLORREF *Colors = Section ? MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0) : NULL;

    if (!Colors)
        ExitProcess(1);
    for (INT Index = 0; Index <= COLOR_MENUBAR; Index++)
        Colors[Index] = GetSysColor(Index);
    UnmapViewOfFile(Colors);
    CloseHandle(Section);
    ExitProcess(0);
}

/* The colors a program started now gets */
static BOOL
ReadInNewProcess(COLORREF *Colors)
{
    WCHAR Self[MAX_PATH], Command[MAX_PATH + 64], Name[32];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD Length, Wait, Code = 1;
    BOOL Started;
    HANDLE Section;
    COLORREF *View = NULL;

    Length = GetModuleFileNameW(NULL, Self, _countof(Self));
    ok(Length && Length < _countof(Self), "The path of the test could not be read: %lu\n", GetLastError());
    if (!Length || Length >= _countof(Self))
        return FALSE;
    wsprintfW(Name, L"SystemStyleColors%lu", GetCurrentProcessId());
    Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0,
                                 (COLOR_MENUBAR + 1) * sizeof(COLORREF), Name);
    if (Section && GetLastError() != ERROR_ALREADY_EXISTS)
        View = MapViewOfFile(Section, FILE_MAP_READ, 0, 0, 0);
    ok(View != NULL, "The memory for the colors could not be created: %lu\n", GetLastError());
    wsprintfW(Command, L"\"%s\" SystemStyleColors %s", Self, Name);
    Started = View && CreateProcessW(Self, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
    ok(!View || Started, "A new process could not be started: %lu\n", GetLastError());
    if (Started)
    {
        Wait = WaitForSingleObject(Process.hProcess, GUARD_TIME);
        ok(Wait == WAIT_OBJECT_0, "The new process did not end: %lu\n", Wait);
        if (Wait != WAIT_OBJECT_0)
        {
            TerminateProcess(Process.hProcess, 1);
            Wait = WaitForSingleObject(Process.hProcess, GUARD_TIME);
            ok(Wait == WAIT_OBJECT_0, "The new process is still there after it was ended: %lu\n", Wait);
        }
        else
        {
            GetExitCodeProcess(Process.hProcess, &Code);
            ok(!Code, "The new process could not report its colors: %lu\n", Code);
        }
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
        if (!Code)
            CopyMemory(Colors, View, (COLOR_MENUBAR + 1) * sizeof(COLORREF));
    }
    if (View)
        UnmapViewOfFile(View);
    if (Section)
        CloseHandle(Section);
    return !Code;
}

START_TEST(SystemStyleColors)
{
    HMODULE User32 = GetModuleHandleW(L"user32.dll");
    PFN_GET_TABLE pGet = (PFN_GET_TABLE)GetProcAddress(User32, "UserGetSysColorTable");
    PFN_SET_TABLE pSet = (PFN_SET_TABLE)GetProcAddress(User32, "UserSetSysColorTable");
    PFN_SET_STYLE pSetStyle =
        (PFN_SET_STYLE)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"), MAKEINTRESOURCEA(65));
    COLORREF Live[COLOR_MENUBAR + 1], Defaults[COLOR_MENUBAR + 1], Classic[COLOR_MENUBAR + 1], Again[COLOR_MENUBAR + 1];
    COLORREF Before[COLOR_MENUBAR + 1], After[COLOR_MENUBAR + 1];
    WCHAR Path[MAX_PATH], Color[MAX_PATH], Size[MAX_PATH];
    INT Elements[COLOR_MENUBAR + 1];
    BOOL Tables = pGet && pSet, Read, ReadClassic = FALSE;
    HRESULT Result;
    HTHEME Theme;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 3)
        ReportColors(Arguments[2]);
    if (!pSetStyle)
    {
        skip("The visual style can't be switched\n");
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
    if (!ReadInNewProcess(Before))
        return;
    if (Tables)
    {
        Read = pGet(FALSE, _countof(Live), Live) && pGet(TRUE, _countof(Defaults), Defaults);
        ok(Read, "The colors could not be read\n");
        if (!Read)
            return;
    }
    else
        skip("The system has no functions for a separate table of light colors\n");

    Result = pSetStyle(NULL, NULL, NULL, 0);
    if (!Tables && Result == HRESULT_FROM_NT(STATUS_ACCESS_DENIED))
        skip("Windows 11 does not turn the visual style off\n");
    else
        ok_hr(Result, S_OK);
    if (Tables)
    {
        CheckDefaults(pGet, Defaults, L"after the visual style was turned off");
        ReadClassic = pGet(FALSE, _countof(Classic), Classic);
        ok(ReadClassic, "The classic colors could not be read\n");
    }
    ok_hr(pSetStyle(Path, Color, Size, 0), S_OK);
    if (Tables)
        CheckDefaults(pGet, Defaults, L"after the visual style was turned on again");
    if (ReadInNewProcess(After))
    {
        for (INT Index = 0; Index < _countof(After); Index++)
        {
            if (!IsFrameColor(Index))
                ok(After[Index] == Before[Index], "A new process gets %06lx instead of %06lx for color %d\n",
                   After[Index], Before[Index], Index);
        }
    }

    if (Tables)
    {
        ok_hr(pSetStyle(NULL, NULL, NULL, 0), S_OK);
        Read = pGet(FALSE, _countof(Again), Again);
        ok(Read, "The classic colors could not be read again\n");
        for (INT Index = 0; ReadClassic && Read && Index < _countof(Again); Index++)
            ok(Again[Index] == Classic[Index], "Classic color %d is %06lx instead of %06lx after a second switch\n", Index,
               Again[Index], Classic[Index]);
        ok_hr(pSetStyle(Path, Color, Size, 0), S_OK);
        ok(pSet(FALSE, _countof(Live), Elements, Live), "The live colors could not be restored\n");
        ok(pSet(TRUE, _countof(Defaults), Elements, Defaults), "The light colors could not be restored\n");
    }
}
