/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the Themes page of Settings and the flat look Settings has in the Sab themes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <libernt/lnttheme.h>
#include "backdrop.h"

static DWORD
RunSettings(PCWSTR Arguments, BOOL Wait, HANDLE *Process)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Code = 0;

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" %s", Path, Arguments);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
        return GetLastError();
    CloseHandle(Info.hThread);
    if (Wait)
    {
        WaitForSingleObject(Info.hProcess, INFINITE);
        GetExitCodeProcess(Info.hProcess, &Code);
        CloseHandle(Info.hProcess);
    }
    else
    {
        WaitForInputIdle(Info.hProcess, INFINITE);
        *Process = Info.hProcess;
    }
    return Code;
}

static VOID
CheckSelection(PCWSTR Expected)
{
    WCHAR Text[MAX_PATH] = L"";
    DWORD Size = sizeof(Text);

    RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Text, &Size);
    ok(!lstrcmpiW(Text, Expected), "The theme is \"%ls\" instead of \"%ls\"\n", Text, Expected);
}

/* The theme tiles are the owner-drawn buttons 100 px high plus a caption */
static BOOL CALLBACK
CountTile(HWND Window, LPARAM Param)
{
    WCHAR Class[16];
    RECT Box;

    if (GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpiW(Class, L"Button") &&
        GetWindowRect(Window, &Box) && Box.bottom - Box.top == MulDiv(121, GetDpiForWindow(Window), 96))
        (*(UINT *)Param)++;
    return TRUE;
}

static BOOL CALLBACK
CountGlobal(LNT_THEME_KIND Kind, PCWSTR Id, PCWSTR Name, PVOID Context)
{
    if (Kind == LntThemeKindGlobal)
        (*(UINT *)Context)++;
    return TRUE;
}

static VOID
CheckPage(PCWSTR Name, COLORREF Background, COLORREF Selected, UINT Themes)
{
    HANDLE Process = NULL;
    HWND Window, Tree, Back;
    UINT Dpi, Tiles = 0;
    COLORREF Side, Pane;
    RECT Box;
    HDC Dc;

    if (RunSettings(L"ms-settings:themes", FALSE, &Process) || !Process)
    {
        skip("systemsettings.exe did not start\n");
        return;
    }
    Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    ok(Window != NULL, "%ls: the Settings window is missing\n", Name);
    if (Window)
    {
        Dpi = GetDpiForWindow(Window);
        EnumChildWindows(Window, CountTile, (LPARAM)&Tiles);
        ok(Tiles == Themes + 2, "%ls: the page shows %u themes instead of %u\n", Name, Tiles, Themes + 2);
        if (Background != CLR_INVALID)
        {
            Tree = FindWindowExW(Window, NULL, WC_TREEVIEWW, NULL);
            GetWindowRect(Tree, &Box);
            MapWindowPoints(NULL, Window, (POINT *)&Box, 2);
            ok(Box.right == MulDiv(228, Dpi, 96), "%ls: the sidebar is %ld px wide\n", Name, Box.right);
            ok(SendMessageW(Tree, TVM_GETITEMHEIGHT, 0, 0) == MulDiv(38, Dpi, 96), "%ls: a sidebar row is %ld px tall\n",
               Name, (LONG)SendMessageW(Tree, TVM_GETITEMHEIGHT, 0, 0));
            Back = FindWindowExW(Window, NULL, TOOLBARCLASSNAMEW, NULL);
            GetWindowRect(Back, &Box);
            ok(Back && IsWindowVisible(Back) && Box.right - Box.left == MulDiv(32, Dpi, 96),
               "%ls: the title bar has no single back button\n", Name);
            RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
            WaitForFrames();
            Dc = GetDC(Window);
            Side = GetPixel(Dc, MulDiv(3, Dpi, 96), MulDiv(300, Dpi, 96));
            Pane = GetPixel(Dc, MulDiv(228 + 6, Dpi, 96), MulDiv(300, Dpi, 96));
            {
                HDC TreeDc = GetDC(Tree);
                COLORREF Row;

                /* Personalization is the fourth row */
                Row = GetPixel(TreeDc, MulDiv(200, Dpi, 96), MulDiv(3 * 38 + 18, Dpi, 96));
                ReleaseDC(Tree, TreeDc);
                ok(abs(GetRValue(Row) - GetRValue(Selected)) <= 2 &&
                       abs(GetGValue(Row) - GetGValue(Selected)) <= 2 && abs(GetBValue(Row) - GetBValue(Selected)) <= 2,
                   "%ls: the selected row is 0x%06lx instead of 0x%06lx\n", Name, Row, Selected);
            }
            ReleaseDC(Window, Dc);
            ok(Side == Background && Pane == Background,
               "%ls: the sidebar is 0x%06lx and the page 0x%06lx instead of 0x%06lx\n", Name, Side, Pane, Background);
        }
        PostMessageW(Window, WM_CLOSE, 0, 0);
    }
    else
    {
        TerminateProcess(Process, 1);
    }
    WaitForSingleObject(Process, INFINITE);
    CloseHandle(Process);
}

typedef struct _FIND_BUTTON
{
    PCWSTR Text;
    HWND Found;
} FIND_BUTTON;

static BOOL CALLBACK
FindButton(HWND Window, LPARAM Param)
{
    FIND_BUTTON *Find = (FIND_BUTTON *)Param;
    WCHAR Class[16], Text[128];

    if (!IsWindowVisible(Window) || !GetClassNameW(Window, Class, _countof(Class)) || lstrcmpiW(Class, L"Button") ||
        !GetWindowTextW(Window, Text, _countof(Text)) || StrCmpNW(Text, Find->Text, lstrlenW(Find->Text)))
        return TRUE;
    Find->Found = Window;
    return FALSE;
}

/* Clicks the middle of a control with the mouse, and waits for Settings to handle it */
static BOOL
ClickWindow(HWND Window, HWND Control, LONG Offset)
{
    INPUT Input[3];
    RECT Box;
    LONG X, Y;

    if (!Control || !GetWindowRect(Control, &Box))
        return FALSE;
    X = (Box.left + Box.right) / 2;
    Y = Box.top + Offset;
    ZeroMemory(Input, sizeof(Input));
    for (UINT i = 0; i < _countof(Input); i++)
    {
        Input[i].type = INPUT_MOUSE;
        Input[i].mi.dx = MulDiv(X, 65535, GetSystemMetrics(SM_CXSCREEN) - 1);
        Input[i].mi.dy = MulDiv(Y, 65535, GetSystemMetrics(SM_CYSCREEN) - 1);
        Input[i].mi.dwFlags = MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_MOVE;
    }
    Input[1].mi.dwFlags |= MOUSEEVENTF_LEFTDOWN;
    Input[2].mi.dwFlags |= MOUSEEVENTF_LEFTUP;
    if (SendInput(_countof(Input), Input, sizeof(INPUT)) != _countof(Input))
        return FALSE;
    Sleep(3000);
    SendMessageW(Window, WM_NULL, 0, 0);
    return TRUE;
}

/* Personalization -> Themes -> a theme's picture -> the back button of the title bar, all with the mouse */
static VOID
CheckClicks(VOID)
{
    FIND_BUTTON Row = { L"Themes" }, Dark = { L"Sab Dark" }, Again = { L"Themes" };
    HANDLE Process = NULL;
    HWND Window;

    if (RunSettings(L"ms-settings:personalization", FALSE, &Process) || !Process)
    {
        skip("systemsettings.exe did not start\n");
        return;
    }
    Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    ok(Window != NULL, "The Settings window is missing\n");
    if (Window)
    {
        SetForegroundWindow(Window);
        EnumChildWindows(Window, FindButton, (LPARAM)&Row);
        ok(ClickWindow(Window, Row.Found, 20), "Personalization has no Themes row\n");
        EnumChildWindows(Window, FindButton, (LPARAM)&Dark);
        ok(ClickWindow(Window, Dark.Found, 40), "The Themes row did not open the pictures\n");
        CheckSelection(L"org.libernt.sabdark");
        ok(ClickWindow(Window, FindWindowExW(Window, NULL, TOOLBARCLASSNAMEW, NULL), 16), "There is no back button\n");
        EnumChildWindows(Window, FindButton, (LPARAM)&Again);
        ok(Again.Found != NULL, "The back button did not return to Personalization\n");
        PostMessageW(Window, WM_CLOSE, 0, 0);
    }
    else
    {
        TerminateProcess(Process, 1);
    }
    WaitForSingleObject(Process, INFINITE);
    CloseHandle(Process);
}

START_TEST(ThemesPage)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pEnum)(LNT_ENUM_THEME_PROC, PVOID) =
        Engine ? (PVOID)GetProcAddress(Engine, "LntThemeEnumThemes") : NULL;
    UINT Themes = 0;

    if (!pEnum)
    {
        skip("lnttheme.dll is missing\n");
        return;
    }
    pEnum(CountGlobal, &Themes);
    ok(RunSettings(L"/selftest settings-choose themes Theme \"Sab Dark\"", TRUE, NULL) == 0, "Sab Dark was not chosen\n");
    CheckSelection(L"org.libernt.sabdark");
    CheckPage(L"Sab Dark", RGB(0x20, 0x27, 0x2F), RGB(0x2F, 0x39, 0x44), Themes);
    ok(RunSettings(L"/selftest settings-choose themes Theme Sab", TRUE, NULL) == 0, "Sab was not chosen\n");
    CheckSelection(L"org.libernt.sab");
    CheckPage(L"Sab", RGB(0xF0, 0xF5, 0xFA), RGB(0xE3, 0xE9, 0xF0), Themes);
    CheckClicks();
    ok(RunSettings(L"/selftest settings-choose themes Theme LiberNT", TRUE, NULL) == 0, "LiberNT was not chosen\n");
    CheckPage(L"LiberNT", CLR_INVALID, CLR_INVALID, Themes);
}
