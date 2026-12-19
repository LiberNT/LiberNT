/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that LiberNT Setup draws its dark pages with grayscale text, free of ClearType colour fringes, and
 *              keeps its whole page when a theme with a taller title bar is chosen
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>
#include <dwmapi.h>
#include <libernt/lnttheme.h>

#define IDC_LANGUAGELIST 2251

typedef struct _LIST_FIND
{
    DWORD ProcessId;
    HWND List;
} LIST_FIND;

static BOOL CALLBACK
FindListChild(HWND Window, LPARAM Parameter)
{
    LIST_FIND *Find = (LIST_FIND *)Parameter;

    if (GetDlgCtrlID(Window) == IDC_LANGUAGELIST && IsWindowVisible(Window))
    {
        Find->List = Window;
        return FALSE;
    }
    return TRUE;
}

static BOOL CALLBACK
FindSetupList(HWND Window, LPARAM Parameter)
{
    LIST_FIND *Find = (LIST_FIND *)Parameter;
    DWORD ProcessId = 0;

    GetWindowThreadProcessId(Window, &ProcessId);
    if ((!Find->ProcessId || ProcessId == Find->ProcessId) && IsWindowVisible(Window))
        EnumChildWindows(Window, FindListChild, Parameter);
    return Find->List == NULL;
}

/* Colours and the largest channel spread of what the list shows on screen: ClearType fringes spread the channels */
static INT
ScreenFringe(HWND List, PINT Colours)
{
    RECT Box;
    HDC Screen = GetDC(NULL);
    DWORD Seen[64];
    INT Fringe = 0, Count = 0, j;
    LONG X, Y;

    GetWindowRect(List, &Box);
    for (Y = Box.top + 3; Y < Box.bottom - 3; Y++)
    {
        for (X = Box.left + 3; X < Box.left + (Box.right - Box.left) * 2 / 3; X++)
        {
            COLORREF Pixel = GetPixel(Screen, X, Y);
            INT Red = GetRValue(Pixel), Green = GetGValue(Pixel), Blue = GetBValue(Pixel);

            Fringe = max(Fringe, max(Red, max(Green, Blue)) - min(Red, min(Green, Blue)));
            for (j = 0; j < Count && Seen[j] != Pixel; j++)
            {
            }
            if (j == Count && Count < ARRAYSIZE(Seen))
                Seen[Count++] = Pixel;
        }
    }
    ReleaseDC(NULL, Screen);
    *Colours = Count;
    return Fringe;
}

static VOID
TestThemeSwitch(HWND Setup)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    HRESULT (WINAPI *pClear)(VOID) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    INT Caption = GetSystemMetrics(SM_CYCAPTION);
    RECT Before, After;

    if (!pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
    {
        Previous[0] = 0;
    }
    GetClientRect(Setup, &Before);
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    SendMessageW(Setup, WM_NULL, 0, 0);
    if (GetSystemMetrics(SM_CYCAPTION) == Caption)
        skip("The title bar kept its height of %d\n", Caption);
    GetClientRect(Setup, &After);
    ok(EqualRect(&Before, &After), "Setup's page went from %ldx%ld to %ldx%ld when the title bar went from %d to %d\n",
       Before.right, Before.bottom, After.right, After.bottom, Caption, GetSystemMetrics(SM_CYCAPTION));
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}

START_TEST(setupfont)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Setup[MAX_PATH], CommandLine[MAX_PATH + 2], Drive[MAX_PATH], Architecture[32];
    LIST_FIND Find = { 0 };
    DWORD Waited;
    INT Colours = 0, Fringe;

    if (!GetEnvironmentVariableW(L"SystemDrive", Drive, ARRAYSIZE(Drive)) ||
        !GetEnvironmentVariableW(L"PROCESSOR_ARCHITECTURE", Architecture, ARRAYSIZE(Architecture)) ||
        FAILED(StringCchPrintfW(Setup, ARRAYSIZE(Setup), L"%s\\%s\\libernt.exe", Drive,
                                _wcsicmp(Architecture, L"x86") == 0 ? L"I386" : Architecture)) ||
        GetFileAttributesW(Setup) == INVALID_FILE_ATTRIBUTES)
    {
        skip("This system has no LiberNT Setup\n");
        return;
    }
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\"", Setup);
    if (!CreateProcessW(Setup, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "Setup did not start: %lu\n", GetLastError());
        return;
    }
    WaitForInputIdle(Process.hProcess, 8000);
    Find.ProcessId = Process.dwProcessId;
    /* Polls for the page Setup shows on its own, up to the given bound */
    for (Waited = 0; !Find.List && Waited < 8000; Waited += 100)
    {
        /* Setup runs only once: a second copy brings the one that is already open forward and leaves */
        if (WaitForSingleObject(Process.hProcess, 0) == WAIT_OBJECT_0)
            Find.ProcessId = 0;
        EnumWindows(FindSetupList, (LPARAM)&Find);
        if (!Find.List)
            Sleep(100);
    }
    ok(Find.List != NULL, "Setup shows no language list\n");
    if (Find.List)
    {
        RedrawWindow(Find.List, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        DwmFlush();
        Fringe = ScreenFringe(Find.List, &Colours);
        ok(Colours > 8, "The language list shows %d colours instead of smoothed text\n", Colours);
        ok(Fringe <= 16, "The language list spreads its colour channels by %d on the dark page\n", Fringe);
        TestThemeSwitch(GetAncestor(Find.List, GA_ROOT));
    }
    TerminateProcess(Process.hProcess, 0);
    WaitForSingleObject(Process.hProcess, 5000);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}
