/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests where a process that was given a monitor gets its default windows
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include "defwindow.h"

static BOOL
StartChild(HMONITOR Monitor, DWORD Flags, const POINT *Position, PLACES *Places)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Image[MAX_PATH];
    DWORD Code = 1;

    ZeroMemory(Places, sizeof(*Places));
    GetModuleFileNameW(NULL, Image, ARRAYSIZE(Image));
    lstrcpyW(wcsrchr(Image, L'\\') + 1, L"user32_apitest_defwindow.exe");
    Startup.dwFlags = Flags | (Position ? STARTF_USEPOSITION : 0);
    Startup.hStdOutput = Monitor;
    Startup.dwX = Position ? Position->x : 0;
    Startup.dwY = Position ? Position->y : 0;
    if (!CreateProcessW(Image, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcess failed: %lu\n", GetLastError());
        return FALSE;
    }
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    ok(Code == 0, "the child ended with %lu\n", Code);
    return Code == 0;
}

static VOID
CheckCascade(PCSTR Name, HMONITOR Expected, const PLACES *Places)
{
    MONITORINFO Info = { sizeof(Info) };
    LONG Step = GetSystemMetrics(SM_CYSIZE) + GetSystemMetrics(SM_CYFRAME), X, Y, PreviousX = 0;
    ULONG Index, Distinct = 0;

    GetMonitorInfoW(Expected, &Info);
    for (Index = 0; Index < CASCADE; Index++)
    {
        X = Places->Cascade[Index].left - Info.rcMonitor.left;
        Y = Places->Cascade[Index].top - Info.rcMonitor.top;
        ok(MonitorFromRect(&Places->Cascade[Index], MONITOR_DEFAULTTONULL) == Expected, "%s: window %lu is at %s\n", Name, Index,
           wine_dbgstr_rect(&Places->Cascade[Index]));
        ok(X == Y && X >= Step && X % Step == 0, "%s: window %lu is (%ld,%ld) from the corner of its monitor, steps are %ld\n",
           Name, Index, X, Y, Step);
        ok(Index == 0 || X == PreviousX + Step || X == Step, "%s: window %lu is at step offset %ld after %ld\n", Name, Index, X,
           PreviousX);
        if (Index != 0 && X != PreviousX)
            Distinct++;
        PreviousX = X;
    }
    ok(Distinct != 0, "%s: all windows are on one spot\n", Name);
    ok(Places->Wide.left == Info.rcMonitor.left, "%s: the wide window is at %s\n", Name, wine_dbgstr_rect(&Places->Wide));
    ok(MonitorFromRect(&Places->Maximized, MONITOR_DEFAULTTONULL) == Expected, "%s: the maximized window is at %s\n", Name,
       wine_dbgstr_rect(&Places->Maximized));
}

typedef struct _OTHER_DISPLAY
{
    WCHAR Name[CCHDEVICENAME];
    DEVMODEW Mode;
    HMONITOR Monitor;
    RECT Rect;
} OTHER_DISPLAY;

static BOOL CALLBACK
FindOther(HMONITOR Monitor, HDC Dc, LPRECT Rect, LPARAM Param)
{
    OTHER_DISPLAY *Other = (OTHER_DISPLAY *)Param;
    MONITORINFOEXW Info;

    Info.cbSize = sizeof(Info);
    if (!GetMonitorInfoW(Monitor, (MONITORINFO *)&Info) || (Info.dwFlags & MONITORINFOF_PRIMARY))
        return TRUE;
    Other->Monitor = Monitor;
    Other->Rect = Info.rcMonitor;
    lstrcpynW(Other->Name, Info.szDevice, ARRAYSIZE(Other->Name));
    return FALSE;
}

static VOID
TestSide(PCSTR Name, OTHER_DISPLAY *Other, LONG X, LONG Y, PLACES *Places)
{
    POINT Position = { 30, 40 };
    HMONITOR Main;
    DEVMODEW Mode = Other->Mode;
    RECT Expected;
    LONG Result;

    Mode.dmFields = DM_POSITION;
    Mode.dmPosition.x = X;
    Mode.dmPosition.y = Y;
    Result = ChangeDisplaySettingsExW(Other->Name, &Mode, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%s: moving the display returned %ld\n", Name, Result);
    if (Result != DISP_CHANGE_SUCCESSFUL)
    {
        Mode.dmFields |= DM_PELSWIDTH | DM_PELSHEIGHT;
        Result = ChangeDisplaySettingsExW(Other->Name, &Mode, NULL, 0, NULL);
        ok(Result == DISP_CHANGE_SUCCESSFUL, "%s: moving the display with its size returned %ld\n", Name, Result);
    }
    Main = MonitorFromPoint(Position, MONITOR_DEFAULTTONEAREST);
    if (Result != DISP_CHANGE_SUCCESSFUL || EnumDisplayMonitors(NULL, NULL, FindOther, (LPARAM)Other))
        return;
    ok(Other->Rect.left == X && Other->Rect.top == Y, "%s: the display is at %s\n", Name, wine_dbgstr_rect(&Other->Rect));

    if (StartChild(Other->Monitor, STARTF_MONITOR, NULL, Places))
    {
        ok((Places->Flags & STARTF_MONITOR) && Places->Monitor == Other->Monitor, "%s: the child got flags %#lx, monitor %p not %p\n",
           Name, Places->Flags, Places->Monitor, Other->Monitor);
        CheckCascade(Name, Other->Monitor, Places);
    }
    if (StartChild(Main, STARTF_MONITOR, NULL, Places))
        CheckCascade("main monitor", Main, Places);
    if (StartChild(Other->Monitor, 0, NULL, Places))
        CheckCascade("monitor without its flag", Main, Places);
    if (StartChild((HMONITOR)(ULONG_PTR)0x12345678, STARTF_MONITOR, NULL, Places))
        CheckCascade("no such monitor", Main, Places);
    if (StartChild(Other->Monitor, STARTF_MONITOR, &Position, Places))
    {
        SetRect(&Expected, Position.x, Position.y, Position.x + WIDTH, Position.y + HEIGHT);
        if (Expected.right > Other->Rect.right)
            OffsetRect(&Expected, max(Other->Rect.right - WIDTH, Other->Rect.left) - Expected.left, 0);
        if (Expected.bottom > Other->Rect.bottom)
            OffsetRect(&Expected, 0, max(Other->Rect.bottom - HEIGHT, Other->Rect.top) - Expected.top);
        ok(EqualRect(&Places->Placed, &Expected), "%s: the window with a position is at %s, expected %s\n", Name,
           wine_dbgstr_rect(&Places->Placed), wine_dbgstr_rect(&Expected));
        CheckCascade(Name, Other->Monitor, Places);
    }
}

START_TEST(DefaultWindowMonitor)
{
    OTHER_DISPLAY Other;
    PLACES *Places;
    HANDLE Section;
    DEVMODEW Original;
    LONG Result;

    ZeroMemory(&Other, sizeof(Other));
    if (EnumDisplayMonitors(NULL, NULL, FindOther, (LPARAM)&Other) || Other.Monitor == NULL)
    {
        skip("the desktop has one monitor\n");
        return;
    }
    Other.Mode.dmSize = sizeof(Other.Mode);
    ok(EnumDisplaySettingsW(Other.Name, ENUM_CURRENT_SETTINGS, &Other.Mode), "%ls has no current settings\n", Other.Name);
    Original = Other.Mode;
    Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Places), SHARED_NAME);
    Places = Section ? MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, sizeof(*Places)) : NULL;
    ok(Places != NULL, "no shared memory: %lu\n", GetLastError());
    if (Places == NULL)
        return;

    TestSide("right", &Other, GetSystemMetrics(SM_CXSCREEN), 16, Places);
    TestSide("left", &Other, -(LONG)Original.dmPelsWidth, -16, Places);

    Original.dmFields = DM_POSITION;
    Result = ChangeDisplaySettingsExW(Other.Name, &Original, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "moving the display back returned %ld\n", Result);
    UnmapViewOfFile(Places);
    CloseHandle(Section);
}
