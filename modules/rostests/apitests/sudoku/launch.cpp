/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Start sudoku.exe, play and start it again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "game.h"
#include "resource.h"
#include <apitest.h>
#include <windows.h>
#include <strsafe.h>

using namespace Sudoku;

static const WCHAR Key[] = L"Software\\LiberNT\\Sudoku";
static const WCHAR Kept[] = L"Software\\LiberNT\\SudokuKept";

struct Program
{
    PROCESS_INFORMATION Process;
    HWND Main;
};

static BOOL CALLBACK
FindMain(HWND Window, LPARAM Param)
{
    if (IsWindowVisible(Window) && !GetWindow(Window, GW_OWNER))
    {
        *(HWND *)Param = Window;
        return FALSE;
    }
    return TRUE;
}

static bool
Launch(const WCHAR *Path, Program *Run)
{
    STARTUPINFOW Startup = { sizeof(Startup) };

    Run->Main = NULL;
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Run->Process))
    {
        ok(0, "Cannot start %ls: %lu\n", Path, GetLastError());
        return false;
    }
    ok_long(WaitForInputIdle(Run->Process.hProcess, 10000), 0);
    EnumThreadWindows(Run->Process.dwThreadId, FindMain, (LPARAM)&Run->Main);
    ok(Run->Main != NULL, "Sudoku shows no window\n");
    if (Run->Main)
        UpdateWindow(Run->Main);
    return true;
}

static void
Close(Program *Run)
{
    DWORD_PTR Result;

    if (Run->Main)
        SendMessageTimeoutW(Run->Main, WM_CLOSE, 0, 0, SMTO_NORMAL, 10000, &Result);
    if (WaitForSingleObject(Run->Process.hProcess, 10000) != WAIT_OBJECT_0)
    {
        ok(0, "Sudoku does not close\n");
        TerminateProcess(Run->Process.hProcess, 0);
        WaitForSingleObject(Run->Process.hProcess, INFINITE);
    }
    CloseHandle(Run->Process.hThread);
    CloseHandle(Run->Process.hProcess);
}

static void
Send(const Program *Run, UINT Message, WPARAM Param, LPARAM Data)
{
    DWORD_PTR Result;

    ok(SendMessageTimeoutW(Run->Main, Message, Param, Data, SMTO_NORMAL, 10000, &Result) != 0,
       "Sudoku does not answer message %x\n", Message);
}

static bool
ReadGame(Board *Game)
{
    WCHAR Wide[Board::TextSize] = L"";
    char Text[Board::TextSize];
    DWORD Size = sizeof(Wide);
    uint32_t Time;
    bool Helped;
    LSTATUS Status = RegGetValueW(HKEY_CURRENT_USER, Key, L"Game", RRF_RT_REG_SZ, NULL, Wide, &Size);

    ok_long(Status, ERROR_SUCCESS);
    WideCharToMultiByte(CP_ACP, 0, Wide, -1, Text, sizeof(Text), NULL, NULL);
    ok(Game->Load(Text, &Time, &Helped), "The saved game does not load: %s\n", Text);
    return Status == ERROR_SUCCESS;
}

static void
CheckLetters(HMENU Menu, const WCHAR *Title)
{
    WCHAR Used[64], Text[128];
    int Count = 0, Items = GetMenuItemCount(Menu);

    ok(Items > 0, "Menu %ls is empty\n", Title);
    for (int i = 0; i < Items; i++)
    {
        const WCHAR *Mark;
        WCHAR Letter;
        if (!GetMenuStringW(Menu, i, Text, _countof(Text), MF_BYPOSITION))
            continue;
        Mark = wcschr(Text, L'&');
        ok(Mark != NULL, "%ls has no letter\n", Text);
        Letter = Mark ? (WCHAR)(ULONG_PTR)CharUpperW((LPWSTR)(ULONG_PTR)Mark[1]) : 0;
        for (int k = 0; Letter && k < Count; k++)
            ok(Used[k] != Letter, "Menu %ls uses %c twice, again in %ls\n", Title, (char)Letter, Text);
        if (Letter && Count < (int)_countof(Used))
            Used[Count++] = Letter;
        if (GetSubMenu(Menu, i))
            CheckLetters(GetSubMenu(Menu, i), Text);
    }
}

static void
CheckWindow(HWND Main)
{
    RECT Window, Client, Frame = { 0, 0, 0, 0 };
    MONITORINFO Desk = { sizeof(Desk) };
    UINT Dpi = GetDpiForWindow(Main);
    int Width, Height, Bright = 0;
    WCHAR Title[32] = L"";
    HDC Dc;

    GetWindowTextW(Main, Title, _countof(Title));
    ok_wstr(Title, L"Sudoku");
    GetWindowRect(Main, &Window);
    GetClientRect(Main, &Client);
    ok(GetMonitorInfoW(MonitorFromWindow(Main, MONITOR_DEFAULTTONEAREST), &Desk), "No monitor\n");
    ok(Window.left >= Desk.rcWork.left && Window.top >= Desk.rcWork.top && Window.right <= Desk.rcWork.right &&
       Window.bottom <= Desk.rcWork.bottom, "The window %ld, %ld, %ld, %ld leaves the desktop %ld, %ld\n", Window.left,
       Window.top, Window.right, Window.bottom, Desk.rcWork.right, Desk.rcWork.bottom);
    Game::SizeFor(62 * Dpi / 96.0f, Dpi / 96.0f, &Width, &Height);
    Frame.right = Width;
    Frame.bottom = Height;
    AdjustWindowRectExForDpi(&Frame, GetWindowLongW(Main, GWL_STYLE), TRUE, GetWindowLongW(Main, GWL_EXSTYLE), Dpi);
    if (Frame.right - Frame.left <= Desk.rcWork.right - Desk.rcWork.left &&
        Frame.bottom - Frame.top <= Desk.rcWork.bottom - Desk.rcWork.top)
    {
        ok_long(Client.right, Width);
        ok_long(Client.bottom, Height);
    }
    ok_int(GetMenuItemCount(GetMenu(Main)), 4);
    CheckLetters(GetMenu(Main), L"bar");

    Dc = GetDC(Main);
    ok_hex(GetPixel(Dc, 3, 3), RGB(28, 32, 40));
    for (int y = Client.bottom / 40; y < Client.bottom / 3; y++)
    {
        for (int x = Client.right / 40; x < Client.right / 3; x += 2)
            Bright += GetRValue(GetPixel(Dc, x, y)) > 230;
    }
    ok(Bright > 50, "Only %d pixels of numbers\n", Bright);
    ReleaseDC(Main, Dc);
}

static void
CheckResources(const WCHAR *Path)
{
    HMODULE Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE);
    const void *Data[(int)Icon::Count];
    DWORD Size[(int)Icon::Count];
    WCHAR Text[1024];

    ok(Module != NULL, "Cannot load %ls, error %lu\n", Path, GetLastError());
    for (int i = 0; Module && i < (int)Icon::Count; i++)
    {
        HRSRC Found = FindResourceW(Module, MAKEINTRESOURCEW(IDR_ICON_FIRST + i), (LPCWSTR)RT_RCDATA);
        Size[i] = Found ? SizeofResource(Module, Found) : 0;
        Data[i] = Found ? LockResource(LoadResource(Module, Found)) : NULL;
        ok(Data[i] != NULL && Size[i], "Icon %d is missing\n", i);
        for (int k = 0; k < i; k++)
            ok(Size[i] != Size[k] || memcmp(Data[i], Data[k], Size[i]), "Icons %d and %d are the same\n", k, i);
    }
    for (int i = 0; Module && i < 7; i++)
    {
        ok(LoadStringW(Module, IDS_DAY_FIRST + i, Text, _countof(Text)) > 0, "Day %d has no name\n", i);
        ok(LoadStringW(Module, IDS_HINT_WRONG + i, Text, _countof(Text)) > 0, "Hint %d has no text\n", i);
    }
    ok(LoadStringW(Module, IDS_HOW_TEXT, Text, _countof(Text)) > 0 && wcsstr(Text, L"zoom."), "The help is cut\n");
    if (Module)
        FreeLibrary(Module);
}

START_TEST(launch)
{
    static Board First, Second;
    WCHAR Path[MAX_PATH];
    DWORD Values[7] = { 0 }, Size = sizeof(Values);
    int Cell = 0;
    Program Run;

    GetSystemDirectoryW(Path, _countof(Path));
    StringCchCatW(Path, _countof(Path), L"\\sudoku.exe");
    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
    {
        skip("There is no %ls\n", Path);
        return;
    }
    CheckResources(Path);
    HKEY Old;
    bool Backup = RegCreateKeyW(HKEY_CURRENT_USER, Kept, &Old) == ERROR_SUCCESS;
    if (Backup)
    {
        RegCopyTreeW(HKEY_CURRENT_USER, Key, Old);
        RegDeleteTreeW(HKEY_CURRENT_USER, Key);
    }

    if (Launch(Path, &Run))
    {
        if (Run.Main)
        {
            CheckWindow(Run.Main);
            Send(&Run, WM_COMMAND, CMD_NEW_FIRST + 1, 0);
            Send(&Run, WM_COMMAND, CMD_HINT, 0);
            Send(&Run, WM_COMMAND, CMD_HINT, 0);
            Send(&Run, WM_COMMAND, CMD_SOLID, 0);
        }
        Close(&Run);
        if (ReadGame(&First))
        {
            ok_int((int)First.Difficulty(), (int)Level::Medium);
            ok(First.Touched(), "The number of the hint is not saved\n");
        }
        ok_long(RegGetValueW(HKEY_CURRENT_USER, Key, L"Settings", RRF_RT_REG_BINARY, NULL, Values, &Size),
                ERROR_SUCCESS);
        ok_int((int)Values[0], 1);
        ok_int((int)Values[6], (int)Level::Medium);
    }
    if (Launch(Path, &Run))
    {
        if (Run.Main)
        {
            HMENU View = GetSubMenu(GetMenu(Run.Main), 2);
            SendMessageW(Run.Main, WM_INITMENUPOPUP, (WPARAM)View, MAKELPARAM(2, FALSE));
            ok_hex(GetMenuState(View, CMD_SOLID, MF_BYCOMMAND) & MF_CHECKED, MF_CHECKED);
            ok_hex(GetMenuState(View, CMD_FLAT, MF_BYCOMMAND) & MF_CHECKED, 0);
            Send(&Run, WM_KEYDOWN, VK_RIGHT, 0);
        }
        Close(&Run);
        ReadGame(&Second);
        for (; Cell < Cells; Cell++)
        {
            if (First.Value(Cell) != Second.Value(Cell) || First.Given(Cell) != Second.Given(Cell))
                break;
        }
        ok_int(Cell, Cells);
    }

    if (Backup)
    {
        HKEY New;
        RegDeleteTreeW(HKEY_CURRENT_USER, Key);
        if (RegCreateKeyW(HKEY_CURRENT_USER, Key, &New) == ERROR_SUCCESS)
        {
            RegCopyTreeW(Old, NULL, New);
            RegCloseKey(New);
        }
        RegCloseKey(Old);
        RegDeleteTreeW(HKEY_CURRENT_USER, Kept);
    }
}
