/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Settings rows and groups follow the LiberNT design: rows of their own, group titles and spacing
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <shlwapi.h>
#include <commctrl.h>
#include <dwmapi.h>
#include "backdrop.h"
#include "builtintheme.h"

#define DIP(x) MulDiv((x), (int)Dpi, 96)
/* A Settings process that hangs is ended after this time, which also ends every wait for it */
#define GUARD_TIME 300000
#define PERSONALIZE_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"

typedef struct _SETTINGS
{
    PROCESS_INFORMATION Info;
    HANDLE Guard;
    LONG Ended;
    HWND Window;
    UINT Dpi;
    LONG Left;
    LONG Right;
    COLORREF Page;
} SETTINGS;

static HANDLE SettingsProcess;

typedef struct _ROWS
{
    HWND Parent;
    LONG Left;
    LONG Right;
    HWND Row[48];
    RECT Box[48];
    UINT Count;
} ROWS;

static LONG
ContentGutter(HWND Window)
{
    HWND Child = NULL;
    RECT Client, Box;

    GetClientRect(Window, &Client);
    while ((Child = FindWindowExW(Window, Child, L"ScrollBar", NULL)) != NULL)
    {
        if (!IsWindowVisible(Child))
            continue;
        GetWindowRect(Child, &Box);
        MapWindowPoints(NULL, Window, (POINT *)&Box, 2);
        if (Box.top > Client.top && Box.right > Client.right - 24)
            return Client.right - Box.left;
    }
    return 0;
}

static BOOL
MeasureSettings(SETTINGS *Settings)
{
    UINT Dpi = Settings->Dpi = GetDpiForWindow(Settings->Window);
    RECT Client;
    LONG Space, Width;
    HDC Dc;

    if (!Dpi || !GetClientRect(Settings->Window, &Client))
    {
        ok(0, "The Settings window could not be measured: %lu\n", GetLastError());
        return FALSE;
    }
    Space = max(0, Client.right - DIP(248) - 2 * DIP(44) - ContentGutter(Settings->Window));
    Width = min(Space, DIP(800));
    Settings->Left = DIP(248) + DIP(44) + (Space - Width) / 2;
    Settings->Right = Settings->Left + Width;
    RedrawWindow(Settings->Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    Dc = GetDC(Settings->Window);
    Settings->Page = Dc ? GetPixel(Dc, Settings->Left - DIP(20), DIP(200)) : CLR_INVALID;
    if (Dc)
        ReleaseDC(Settings->Window, Dc);
    ok(Settings->Page != CLR_INVALID, "The page colour of the Settings window could not be read\n");
    return Settings->Page != CLR_INVALID;
}

/* The window is larger on a larger screen: there the texts don't wrap and the pages don't scroll */
static BOOL
ShrinkSettings(SETTINGS *Settings)
{
    UINT Dpi = Settings->Dpi;
    BOOL Shrunk;

    Shrunk = SetWindowPos(Settings->Window, NULL, 0, 0, DIP(760), DIP(560),
                          SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    ok(Shrunk, "The Settings window could not be made smaller: %lu\n", GetLastError());
    return Shrunk && MeasureSettings(Settings);
}

static VOID CALLBACK
EndHungSettings(PVOID Param, BOOLEAN Fired)
{
    SETTINGS *Settings = (SETTINGS *)Param;

    UNREFERENCED_PARAMETER(Fired);
    InterlockedExchange(&Settings->Ended, 1);
    TerminateProcess(Settings->Info.hProcess, 1);
}

/* Dispatches one message at a time until the Settings process ends or the window has shown up */
static VOID
PumpMessages(const HWND *Shown)
{
    MSG Message;

    while ((!Shown || !*Shown) &&
           MsgWaitForMultipleObjectsEx(1, &SettingsProcess, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE) ==
               WAIT_OBJECT_0 + 1)
    {
        if (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
}

static BOOL
OpenSettings(PCWSTR Uri, SETTINGS *Settings)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    DWORD Process = 0, Wait;

    ZeroMemory(Settings, sizeof(*Settings));
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" %s", Path, Uri);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Settings->Info))
    {
        ok(0, "systemsettings.exe did not start: %lu\n", GetLastError());
        return FALSE;
    }
    SettingsProcess = Settings->Info.hProcess;
    if (!CreateTimerQueueTimer(&Settings->Guard, NULL, EndHungSettings, Settings, GUARD_TIME, 0, WT_EXECUTEONLYONCE))
    {
        ok(0, "Settings could not be guarded: %lu\n", GetLastError());
        Settings->Guard = NULL;
        TerminateProcess(Settings->Info.hProcess, 1);
        return FALSE;
    }
    Wait = WaitForInputIdle(Settings->Info.hProcess, GUARD_TIME);
    ok(Wait == 0, "Settings did not become idle: %lu\n", Wait);
    while ((Settings->Window = FindWindowExW(NULL, Settings->Window, L"LiberNTSettingsWindow", NULL)) != NULL)
    {
        GetWindowThreadProcessId(Settings->Window, &Process);
        if (Process == Settings->Info.dwProcessId)
            break;
    }
    ok(Settings->Window != NULL, "The Settings window for %ls is missing\n", Uri);
    if (!Settings->Window)
        return TRUE;
    return MeasureSettings(Settings);
}

static VOID
CloseSettings(SETTINGS *Settings)
{
    if (!Settings->Info.hProcess)
        return;
    if (Settings->Window)
        PostMessageW(Settings->Window, WM_CLOSE, 0, 0);
    /* A button that was moved to a window of this thread may still be asking it to draw */
    PumpMessages(NULL);
    if (Settings->Guard)
        DeleteTimerQueueTimer(NULL, Settings->Guard, INVALID_HANDLE_VALUE);
    ok(!Settings->Ended, "Settings hung and was ended\n");
    SettingsProcess = NULL;
    CloseHandle(Settings->Info.hThread);
    CloseHandle(Settings->Info.hProcess);
}

static BOOL CALLBACK
FindRows(HWND Window, LPARAM Param)
{
    ROWS *Rows = (ROWS *)Param;
    WCHAR Class[32];
    RECT Box;
    UINT i;

    if (GetParent(Window) != Rows->Parent || !GetClassNameW(Window, Class, _countof(Class)) ||
        lstrcmpiW(Class, L"Button") || (GetWindowLongW(Window, GWL_STYLE) & BS_TYPEMASK) != BS_OWNERDRAW ||
        Rows->Count >= _countof(Rows->Row))
        return TRUE;
    GetWindowRect(Window, &Box);
    MapWindowPoints(NULL, Rows->Parent, (POINT *)&Box, 2);
    if (Box.left != Rows->Left || Box.right != Rows->Right)
        return TRUE;
    for (i = Rows->Count; i > 0 && Rows->Box[i - 1].top > Box.top; i--)
    {
        Rows->Row[i] = Rows->Row[i - 1];
        Rows->Box[i] = Rows->Box[i - 1];
    }
    Rows->Row[i] = Window;
    Rows->Box[i] = Box;
    Rows->Count++;
    return TRUE;
}

static VOID
ListRows(const SETTINGS *Settings, ROWS *Rows)
{
    ZeroMemory(Rows, sizeof(*Rows));
    Rows->Parent = Settings->Window;
    Rows->Left = Settings->Left;
    Rows->Right = Settings->Right;
    EnumChildWindows(Settings->Window, FindRows, (LPARAM)Rows);
}

static INT
FindRow(const ROWS *Rows, PCWSTR Title)
{
    WCHAR Text[128];

    for (UINT i = 0; i < Rows->Count; i++)
    {
        if (GetWindowTextW(Rows->Row[i], Text, _countof(Text)) && !lstrcmpW(Text, Title))
            return (INT)i;
    }
    return -1;
}

static COLORREF
RowPixel(HWND Row, LONG X, LONG Y)
{
    HDC Dc = GetDC(Row);
    COLORREF Color = GetPixel(Dc, X, Y);

    ReleaseDC(Row, Dc);
    return Color;
}

static BOOL
ColumnsInked(HWND Row, LONG From, LONG To, LONG Top, LONG Bottom, COLORREF Back)
{
    HDC Dc = GetDC(Row);
    BOOL Ink = FALSE;

    for (LONG X = From; X < To && !Ink; X++)
    {
        for (LONG Y = Top; Y < Bottom && !Ink; Y++)
            Ink = GetPixel(Dc, X, Y) != Back;
    }
    ReleaseDC(Row, Dc);
    return Ink;
}

static BOOL
Shaded(COLORREF Color, COLORREF Page, int First, int Second)
{
    double Keep = (255.0 - First) / 255.0 * (255.0 - Second) / 255.0;

    return abs(GetRValue(Color) - (int)(GetRValue(Page) * Keep + 0.5)) <= 1 &&
           abs(GetGValue(Color) - (int)(GetGValue(Page) * Keep + 0.5)) <= 1 &&
           abs(GetBValue(Color) - (int)(GetBValue(Page) * Keep + 0.5)) <= 1;
}

typedef struct _TILES
{
    HWND Parent;
    LONG Left;
    LONG Top;
    LONG Bottom;
    HWND Tile[4];
    RECT Box[4];
    UINT Count;
} TILES;

static LONG
HeroBottom(const SETTINGS *Settings)
{
    UINT Dpi = Settings->Dpi;
    HDC Dc = GetDC(Settings->Window);
    LONG X = Settings->Left + DIP(12), Y = DIP(120);
    COLORREF Card = GetPixel(Dc, X, Y);

    while (Y < DIP(600) && GetPixel(Dc, X, Y) == Card)
        Y++;
    ReleaseDC(Settings->Window, Dc);
    return Y + 1;
}

static BOOL CALLBACK
FindTiles(HWND Window, LPARAM Param)
{
    TILES *Tiles = (TILES *)Param;
    WCHAR Class[32];
    RECT Box;
    UINT i;

    if (GetParent(Window) != Tiles->Parent || !IsWindowVisible(Window) || !GetClassNameW(Window, Class, _countof(Class)) ||
        lstrcmpiW(Class, L"Button") || (GetWindowLongW(Window, GWL_STYLE) & BS_TYPEMASK) != BS_OWNERDRAW ||
        Tiles->Count >= _countof(Tiles->Tile))
        return TRUE;
    GetWindowRect(Window, &Box);
    MapWindowPoints(NULL, Tiles->Parent, (POINT *)&Box, 2);
    if (Box.left <= Tiles->Left || Box.top < Tiles->Top || Box.bottom > Tiles->Bottom)
        return TRUE;
    for (i = Tiles->Count; i > 0 && Tiles->Box[i - 1].left > Box.left; i--)
    {
        Tiles->Tile[i] = Tiles->Tile[i - 1];
        Tiles->Box[i] = Tiles->Box[i - 1];
    }
    Tiles->Tile[i] = Window;
    Tiles->Box[i] = Box;
    Tiles->Count++;
    return TRUE;
}

static HFONT
HeroFont(UINT Dpi, INT Size, INT Weight, PCWSTR Face)
{
    return CreateFontW(-DIP(Size), 0, 0, 0, Weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, Face);
}

static LONG
SpanWidth(HDC Dc, PCWSTR Text, INT Length)
{
    SIZE Size = { 0, 0 };

    if (Length > 0)
        GetTextExtentPoint32W(Dc, Text, Length, &Size);
    return Size.cx;
}

static INT
SegmentEnd(PCWSTR Text, INT Start)
{
    INT i = Start;

    while (Text[i] && Text[i] != L' ')
    {
        if (Text[i] == L'-' && i > 0 && Text[i - 1] != L' ' && Text[i + 1] && Text[i + 1] != L' ' &&
            (Text[i + 1] < L'0' || Text[i + 1] > L'9'))
            return i + 1;
        i++;
    }
    return i;
}

static INT
NextSegment(PCWSTR Text, INT End)
{
    while (Text[End] == L' ')
        End++;
    return End;
}

static VOID
ContentWidths(HDC Dc, HFONT Font, PCWSTR Text, LONG *Max, LONG *Min)
{
    HGDIOBJ Old = SelectObject(Dc, Font);
    INT Length = lstrlenW(Text), Start = NextSegment(Text, 0);

    while (Length > 0 && Text[Length - 1] == L' ')
        Length--;
    *Max = SpanWidth(Dc, Text, Length);
    *Min = 0;
    while (Text[Start])
    {
        INT End = SegmentEnd(Text, Start);

        *Min = max(*Min, SpanWidth(Dc, Text + Start, End - Start));
        Start = NextSegment(Text, End);
    }
    SelectObject(Dc, Old);
}

static INT
LineCount(HDC Dc, HFONT Font, PCWSTR Text, LONG Width)
{
    HGDIOBJ Old = SelectObject(Dc, Font);
    INT Line = NextSegment(Text, 0), Start = Line, Lines = 0;

    while (Text[Start])
    {
        INT End = SegmentEnd(Text, Start);

        if (Start != Line && SpanWidth(Dc, Text + Line, End - Line) > Width)
        {
            Lines++;
            Line = Start;
            continue;
        }
        Start = NextSegment(Text, End);
    }
    if (Text[Line])
        Lines++;
    SelectObject(Dc, Old);
    return Lines;
}

static VOID
ShrinkItems(const LONG *Base, const LONG *Min, LONG *Size, UINT Count, LONG Space)
{
    BOOL Frozen[4] = { FALSE, FALSE, FALSE, FALSE };
    LONG Sum = 0;
    UINT i;

    for (i = 0; i < Count; i++)
        Sum += Size[i] = Base[i];
    if (Sum <= Space)
        return;
    for (;;)
    {
        BOOL Clamped[4] = { FALSE, FALSE, FALSE, FALSE };
        LONG Used = 0, Scaled = 0, Violation = 0;

        for (i = 0; i < Count; i++)
        {
            Used += Frozen[i] ? Size[i] : Base[i];
            Scaled += Frozen[i] ? 0 : Base[i];
        }
        if (!Scaled)
            return;
        for (i = 0; i < Count; i++)
        {
            LONG Target;

            if (Frozen[i])
                continue;
            Target = Base[i] + MulDiv(Space - Used, Base[i], Scaled);
            Size[i] = max(Target, Min[i]);
            Clamped[i] = Size[i] != Target;
            Violation += Size[i] - Target;
        }
        if (!Violation)
            return;
        for (i = 0; i < Count; i++)
            Frozen[i] = Frozen[i] || Clamped[i];
    }
}

static VOID
ReadUpdateStatus(PWSTR Status, SIZE_T Count)
{
    WCHAR Path[MAX_PATH], Date[64], Time[64];
    ULONGLONG Value = 0;
    DWORD Size = sizeof(Value);
    FILETIME Utc, Local;
    SYSTEMTIME System;

    if (GetEnvironmentVariableW(L"SystemDrive", Path, MAX_PATH - 32) &&
        lstrcatW(Path, L"\\$LiberNT.~BT\\upgrade.ini") && GetPrivateProfileIntW(L"Upgrade", L"TagId", 0, Path))
    {
        lstrcpynW(Status, L"Restart required", (INT)Count);
        return;
    }
    lstrcpynW(Status, L"Last checked: never", (INT)Count);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\LiberNT\\Update", L"LastCheck", RRF_RT_REG_QWORD, NULL, &Value,
                     &Size) != ERROR_SUCCESS || !Value)
        return;
    Utc.dwLowDateTime = (DWORD)Value;
    Utc.dwHighDateTime = (DWORD)(Value >> 32);
    if (FileTimeToLocalFileTime(&Utc, &Local) && FileTimeToSystemTime(&Local, &System) &&
        GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &System, NULL, Date, _countof(Date), NULL) &&
        GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &System, NULL, Time, _countof(Time)))
        wnsprintfW(Status, (INT)Count, L"Last checked: %s %s", Date, Time);
}

static VOID
ReadStorageUse(PWSTR Use, SIZE_T Count)
{
    WCHAR Root[MAX_PATH], Used[32], Total[32];
    ULARGE_INTEGER Available, All, Free;

    Use[0] = 0;
    if (!GetEnvironmentVariableW(L"SystemDrive", Root, MAX_PATH - 2))
        return;
    lstrcatW(Root, L"\\");
    if (!GetDiskFreeSpaceExW(Root, &Available, &All, &Free) || !All.QuadPart)
        return;
    StrFormatByteSizeW((LONGLONG)(All.QuadPart - Free.QuadPart), Used, _countof(Used));
    StrFormatByteSizeW((LONGLONG)All.QuadPart, Total, _countof(Total));
    wnsprintfW(Use, (INT)Count, L"%s used of %s", Used, Total);
}

static VOID
ReadDevice(PWSTR Name, DWORD NameCount, PWSTR Model, DWORD ModelCount)
{
    DWORD Size = NameCount;

    if (!GetComputerNameExW(ComputerNamePhysicalDnsHostname, Name, &Size))
    {
        Size = NameCount;
        if (!GetComputerNameW(Name, &Size))
            Name[0] = 0;
    }
    Size = ModelCount * sizeof(WCHAR);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemProductName",
                     RRF_RT_REG_SZ, NULL, Model, &Size) == ERROR_SUCCESS && Model[0])
        return;
    Size = ModelCount * sizeof(WCHAR);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductName",
                     RRF_RT_REG_SZ, NULL, Model, &Size) != ERROR_SUCCESS || !Model[0])
        lstrcpynW(Model, L"LiberNT", ModelCount);
}

static PCWSTR ShownText[2];
static BOOL ShownPrefix;
static HWND ShownWindow;

static VOID CALLBACK
WindowShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Text[128];

    UNREFERENCED_PARAMETER(Hook);
    UNREFERENCED_PARAMETER(Event);
    UNREFERENCED_PARAMETER(Child);
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(Time);
    if (ShownWindow || Object != OBJID_WINDOW || !InternalGetWindowText(Window, Text, _countof(Text)))
        return;
    for (UINT i = 0; i < _countof(ShownText); i++)
    {
        if (ShownText[i] && (ShownPrefix ? !wcsncmp(Text, ShownText[i], lstrlenW(ShownText[i]))
                                         : !lstrcmpW(Text, ShownText[i])))
        {
            ShownWindow = Window;
            PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
            return;
        }
    }
}

static VOID
ExpectShown(PCWSTR First, PCWSTR Second, BOOL Prefix)
{
    ShownText[0] = First;
    ShownText[1] = Second;
    ShownPrefix = Prefix;
    ShownWindow = NULL;
}

static HWND
WaitShown(VOID)
{
    PumpMessages(&ShownWindow);
    return ShownWindow;
}

static VOID
TestSystemHero(VOID)
{
    WCHAR Name[MAX_COMPUTERNAME_LENGTH + 64], Model[256], Status[128], Use[2][96], Text[256], Want[256];
    PCWSTR TileTitle[2] = { L"LiberNT Update", L"Storage" }, TileDetail[2];
    LONG Width, Top, Bottom, Inner, Item[2], ItemMin[2], Size[2], TileBase[2], TileMin[2], TileSize[2];
    LONG Max[2], Min[2], TitleMax, TitleMin, DetailMax, DetailMin, TilesLeft, TileHeight = 0, DeviceHeight, Content;
    HFONT Subtitle, Body, Strong, Caption;
    HWINEVENTHOOK Hook = NULL;
    SETTINGS Settings;
    TILES Tiles;
    UINT Dpi, i;
    HDC Dc;

    ReadDevice(Name, _countof(Name), Model, _countof(Model));
    ReadUpdateStatus(Status, _countof(Status));
    ReadStorageUse(Use[0], _countof(Use[0]));
    if (!OpenSettings(L"ms-settings:system", &Settings) || !Settings.Window)
        goto Done;
    ReadStorageUse(Use[1], _countof(Use[1]));
    Dpi = Settings.Dpi;
    Top = DIP(112);
    Bottom = HeroBottom(&Settings);
    ZeroMemory(&Tiles, sizeof(Tiles));
    Tiles.Parent = Settings.Window;
    Tiles.Left = Settings.Left;
    Tiles.Top = Top;
    Tiles.Bottom = Bottom;
    EnumChildWindows(Settings.Window, FindTiles, (LPARAM)&Tiles);
    ok(Tiles.Count == 2, "The System header card shows %u tiles instead of the update and storage tiles\n", Tiles.Count);
    if (Tiles.Count != 2)
        goto Done;
    TileDetail[0] = Status;
    InternalGetWindowText(Tiles.Tile[1], Text, _countof(Text));
    TileDetail[1] = !lstrcmpW(Text + lstrlenW(L"Storage "), Use[1]) ? Use[1] : Use[0];
    for (i = 0; i < 2; i++)
    {
        InternalGetWindowText(Tiles.Tile[i], Text, _countof(Text));
        wsprintfW(Want, L"%s %s", TileTitle[i], TileDetail[i]);
        ok(!lstrcmpW(Text, Want), "Header tile %u is named \"%ls\" instead of \"%ls\"\n", i, Text, Want);
        ok((GetWindowLongW(Tiles.Tile[i], GWL_STYLE) & WS_TABSTOP) != 0, "Header tile %u cannot be reached with Tab\n", i);
    }

    Dc = GetDC(NULL);
    Subtitle = HeroFont(Dpi, 20, FW_SEMIBOLD, L"Segoe UI Semibold");
    Body = HeroFont(Dpi, 14, FW_NORMAL, L"Segoe UI Variable Text");
    Strong = HeroFont(Dpi, 14, FW_SEMIBOLD, L"Segoe UI Semibold");
    Caption = HeroFont(Dpi, 12, FW_NORMAL, L"Segoe UI Variable Text");
    Width = Settings.Right - Settings.Left;
    Inner = Width - DIP(24) * 2;
    ContentWidths(Dc, Subtitle, Name, &TitleMax, &TitleMin);
    ContentWidths(Dc, Body, Model, &DetailMax, &DetailMin);
    Item[0] = DIP(56 + 14) + max(TitleMax, DetailMax);
    ItemMin[0] = DIP(56 + 14) + max(TitleMin, DetailMin);
    Item[1] = ItemMin[1] = DIP(8);
    for (i = 0; i < 2; i++)
    {
        ContentWidths(Dc, Strong, TileTitle[i], &Max[0], &Min[0]);
        ContentWidths(Dc, Caption, TileDetail[i], &Max[1], &Min[1]);
        TileBase[i] = DIP(14 + 20 + 12 + 14) + max(Max[0], Max[1]);
        TileMin[i] = DIP(14 + 20 + 12 + 14) + max(Min[0], Min[1]);
        Item[1] += TileBase[i];
        ItemMin[1] += TileMin[i];
    }
    ShrinkItems(Item, ItemMin, Size, 2, Inner - DIP(20));
    ShrinkItems(TileBase, TileMin, TileSize, 2, Size[1] - DIP(8));
    TilesLeft = Size[0] + Size[1] + DIP(20) <= Inner ? Settings.Right - DIP(24) - Size[1]
                                                     : Settings.Left + DIP(24) + Size[0] + DIP(20);
    for (i = 0; i < 2; i++)
    {
        LONG Lines = LineCount(Dc, Strong, TileTitle[i], TileSize[i] - DIP(60)) * DIP(20) +
                     LineCount(Dc, Caption, TileDetail[i], TileSize[i] - DIP(60)) * DIP(16);

        TileHeight = max(TileHeight, DIP(20) + max(DIP(20), Lines));
    }
    DeviceHeight = max(DIP(56), LineCount(Dc, Subtitle, Name, Size[0] - DIP(70)) * DIP(28) +
                                    LineCount(Dc, Body, Model, Size[0] - DIP(70)) * DIP(20));
    Content = max(DeviceHeight, TileHeight);
    DeleteObject(Subtitle);
    DeleteObject(Body);
    DeleteObject(Strong);
    DeleteObject(Caption);
    ReleaseDC(NULL, Dc);

    ok(Bottom - Top == DIP(40) + Content,
       "The header card is %ld pixels tall instead of the 20 24 padding around a %ld pixel device and %ld pixel tiles\n",
       Bottom - Top, DeviceHeight, TileHeight);
    for (i = 0; i < 2; i++)
    {
        LONG Left = i ? TilesLeft + TileSize[0] + DIP(8) : TilesLeft, TileTop = Top + DIP(20) + (Content - TileHeight) / 2;

        ok(Tiles.Box[i].left == Left && Tiles.Box[i].right == Left + TileSize[i] && Tiles.Box[i].top == TileTop &&
               Tiles.Box[i].bottom == TileTop + TileHeight,
           "Header tile %u spans %ld,%ld-%ld,%ld instead of CSS flex %ld,%ld-%ld,%ld\n", i, Tiles.Box[i].left,
           Tiles.Box[i].top, Tiles.Box[i].right, Tiles.Box[i].bottom, Left, TileTop, Left + TileSize[i],
           TileTop + TileHeight);
    }
    {
        LONG Middle = Top + DIP(20) + Content / 2, X, Y, First = -1, Last = -1;
        COLORREF Card;

        Dc = GetDC(Settings.Window);
        Card = GetPixel(Dc, Settings.Left + DIP(12), Middle);
        for (Y = Middle - DIP(28); Y < Middle + DIP(28); Y++)
        {
            for (X = Settings.Left + DIP(16); X < Settings.Left + DIP(24 + 56 + 14); X++)
            {
                if (GetPixel(Dc, X, Y) == Card)
                    continue;
                First = First < 0 ? X : min(First, X);
                Last = max(Last, X);
            }
        }
        ReleaseDC(Settings.Window, Dc);
        ok(First >= Settings.Left + DIP(24 + 4) && Last < Settings.Left + DIP(24 + 4 + 48) && Last > First,
           "The device picture is drawn from %ld to %ld instead of a 48 pixel Fluent laptop or desktop centred in the "
           "56 pixel slot at %ld\n", First, Last, Settings.Left + DIP(24));
    }

    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, WindowShown, Settings.Info.dwProcessId, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "The Update page could not be watched\n");
    if (!Hook)
        goto Done;
    ExpectShown(L"Check now", L"Open", FALSE);
    SendMessageW(Tiles.Tile[0], BM_CLICK, 0, 0);
    ok(WaitShown() != NULL, "Clicking the update tile did not open the LiberNT Update page\n");
    if (ShownWindow)
    {
        RECT Action;

        GetWindowRect(ShownWindow, &Action);
        ok(Action.bottom - Action.top == DIP(32), "An action button is %ld pixels tall instead of 32\n",
           Action.bottom - Action.top);
    }
Done:
    if (Hook)
        UnhookWinEvent(Hook);
    CloseSettings(&Settings);
}

static BOOL CALLBACK
FindCrumb(HWND Window, LPARAM Param)
{
    TILES *Crumbs = (TILES *)Param;
    WCHAR Class[32];
    RECT Box;

    if (GetParent(Window) != Crumbs->Parent || !IsWindowVisible(Window) || !GetClassNameW(Window, Class, _countof(Class)))
        return TRUE;
    if (!lstrcmpiW(Class, L"SysLink"))
        Crumbs->Count = 99;
    if (lstrcmpiW(Class, L"Button") || (GetWindowLongW(Window, GWL_STYLE) & BS_TYPEMASK) != BS_OWNERDRAW ||
        Crumbs->Count >= _countof(Crumbs->Tile))
        return TRUE;
    GetWindowRect(Window, &Box);
    MapWindowPoints(NULL, Crumbs->Parent, (POINT *)&Box, 2);
    if (Box.top != Crumbs->Top || Box.bottom != Crumbs->Bottom)
        return TRUE;
    Crumbs->Tile[Crumbs->Count] = Window;
    Crumbs->Box[Crumbs->Count++] = Box;
    return TRUE;
}

static LONG
InkContrast(HWND Window, LONG Left, LONG Right, LONG Top, LONG Bottom, COLORREF Back, LONG *First)
{
    HDC Dc = GetDC(Window);
    LONG Best = 0;

    *First = -1;
    for (LONG X = Left; X < Right; X++)
    {
        for (LONG Y = Top; Y < Bottom; Y++)
        {
            COLORREF Color = GetPixel(Dc, X, Y);
            LONG Contrast = abs(GetRValue(Color) - GetRValue(Back)) + abs(GetGValue(Color) - GetGValue(Back)) +
                            abs(GetBValue(Color) - GetBValue(Back));

            if (Contrast && *First < 0)
                *First = X;
            Best = max(Best, Contrast);
        }
    }
    ReleaseDC(Window, Dc);
    return Best;
}

static HWND
CreateHost(const SETTINGS *Settings, PCWSTR Class, WNDPROC Proc)
{
    WNDCLASSW Host = { 0 };
    DPI_AWARENESS_CONTEXT Context;
    HWND Window;

    Host.lpfnWndProc = Proc;
    Host.hInstance = GetModuleHandleW(NULL);
    Host.lpszClassName = Class;
    if (!RegisterClassW(&Host))
    {
        ok(0, "The window class could not be registered: %lu\n", GetLastError());
        return NULL;
    }
    /* A button takes over the DPI awareness of its new parent and can't go back to Settings with another one */
    Context = SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(Settings->Window));
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, Class, L"Host", WS_POPUP | WS_VISIBLE, 0, 0, 400, 200,
                             NULL, NULL, Host.hInstance, NULL);
    ok(Window != NULL, "The window could not be created: %lu\n", GetLastError());
    SetThreadDpiAwarenessContext(Context);
    if (!Window)
        UnregisterClassW(Class, Host.hInstance);
    return Window;
}

static VOID
DestroyHost(HWND Window, PCWSTR Class)
{
    DestroyWindow(Window);
    UnregisterClassW(Class, GetModuleHandleW(NULL));
}

static HWND HoverRow, HoverCrumb;
static POINT HoverPoint;
static COLORREF HoverInside, HoverCorner;

/* The Settings thread waits for this procedure, so it can't handle the WM_MOUSELEAVE that a sent move makes it post */
static LRESULT CALLBACK
HoverHostProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_DRAWITEM && HoverCrumb && ((const DRAWITEMSTRUCT *)LParam)->hwndItem == HoverRow)
    {
        HWND Crumb = HoverCrumb;

        HoverCrumb = NULL;
        SendMessageW(Crumb, WM_MOUSEMOVE, 0, MAKELPARAM(HoverPoint.x, HoverPoint.y));
        RedrawWindow(Crumb, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        HoverInside = RowPixel(Crumb, HoverPoint.x, HoverPoint.y);
        HoverCorner = RowPixel(Crumb, 0, 0);
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static BOOL
HoverCrumbOf(const SETTINGS *Settings, HWND Crumb, LONG X, LONG Y)
{
    static const WCHAR Class[] = L"LiberNTSettingsHover";
    HWND Host;
    BOOL Moved, Drawn = FALSE;

    HoverInside = HoverCorner = CLR_INVALID;
    /* Any other button that the Settings thread draws will do, wherever the page puts it */
    HoverRow = NULL;
    while ((HoverRow = FindWindowExW(Settings->Window, HoverRow, L"Button", NULL)) != NULL)
    {
        if (HoverRow != Crumb && (GetWindowLongW(HoverRow, GWL_STYLE) & BS_TYPEMASK) == BS_OWNERDRAW &&
            IsWindowVisible(HoverRow))
            break;
    }
    ok(HoverRow != NULL, "Settings shows no button besides the crumb\n");
    if (!HoverRow)
        return FALSE;
    Host = CreateHost(Settings, Class, HoverHostProc);
    if (!Host)
        return FALSE;
    HoverPoint.x = X;
    HoverPoint.y = Y;
    Moved = SetParent(HoverRow, Host) == Settings->Window;
    ok(Moved, "The row could not be moved: %lu\n", GetLastError());
    if (Moved)
    {
        ok(SetWindowPos(HoverRow, NULL, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE),
           "The row could not be placed: %lu\n", GetLastError());
        HoverCrumb = Crumb;
        RedrawWindow(HoverRow, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        Drawn = HoverCrumb == NULL;
        ok(Drawn, "The row was not drawn\n");
        HoverCrumb = NULL;
        ok(SetParent(HoverRow, Settings->Window) == Host && GetParent(HoverRow) == Settings->Window,
           "The row could not be put back: %lu\n", GetLastError());
    }
    HoverRow = NULL;
    DestroyHost(Host, Class);
    return Drawn;
}

static VOID
TestCrumbHover(VOID)
{
    SETTINGS Settings;
    TILES Crumbs;
    LONG Height;
    COLORREF Before;
    HDC Dc;
    UINT Dpi;

    SetCursorPos(0, 0);
    /* The Storage page always has a drawn row, which HoverCrumbOf needs */
    if (!OpenSettings(L"ms-settings:storagesense", &Settings) || !Settings.Window)
        goto Done;
    Dpi = Settings.Dpi;
    ZeroMemory(&Crumbs, sizeof(Crumbs));
    Crumbs.Parent = Settings.Window;
    Crumbs.Top = DIP(50);
    Crumbs.Bottom = DIP(86);
    EnumChildWindows(Settings.Window, FindCrumb, (LPARAM)&Crumbs);
    ok(Crumbs.Count == 1, "The Storage page shows %u parent crumbs\n", Crumbs.Count);
    if (Crumbs.Count != 1)
        goto Done;
    Height = Crumbs.Box[0].bottom - Crumbs.Box[0].top;
    Dc = GetDC(Crumbs.Tile[0]);
    Before = GetPixel(Dc, DIP(4), Height / 2);
    ReleaseDC(Crumbs.Tile[0], Dc);
    if (HoverCrumbOf(&Settings, Crumbs.Tile[0], DIP(4), Height / 2))
        ok(Before == Settings.Page && HoverInside != CLR_INVALID && HoverInside != Settings.Page && HoverCorner == Settings.Page,
           "Hovering the parent crumb does not fill its radius 8 box with fill-subtle-hover: 0x%06lx became 0x%06lx, the "
           "corner is 0x%06lx and the page 0x%06lx\n", Before, HoverInside, HoverCorner, Settings.Page);
Done:
    CloseSettings(&Settings);
}

static VOID
TestBreadcrumb(VOID)
{
    SETTINGS Settings;
    TILES Crumbs;
    HWINEVENTHOOK Hook = NULL;
    HFONT Title;
    HGDIOBJ Old;
    HDC Dc;
    SIZE Text;
    RECT Box;
    LONG Right, Parent, Current, First;
    UINT Dpi;

    SetCursorPos(0, 0);
    if (!OpenSettings(L"ms-settings:display", &Settings) || !Settings.Window)
        goto Done;
    Dpi = Settings.Dpi;
    ZeroMemory(&Crumbs, sizeof(Crumbs));
    Crumbs.Parent = Settings.Window;
    Crumbs.Top = DIP(50);
    Crumbs.Bottom = DIP(86);
    EnumChildWindows(Settings.Window, FindCrumb, (LPARAM)&Crumbs);
    ok(Crumbs.Count == 1, "The Display page header shows %u painted parent crumbs instead of one System crumb%s\n",
       Crumbs.Count == 99 ? 0 : Crumbs.Count, Crumbs.Count == 99 ? " (it is still a SysLink)" : "");
    if (Crumbs.Count != 1)
        goto Done;
    {
        WCHAR Name[32];

        InternalGetWindowText(Crumbs.Tile[0], Name, _countof(Name));
        ok(!lstrcmpW(Name, L"System"), "The parent crumb is named \"%ls\" instead of System\n", Name);
        ok((GetWindowLongW(Crumbs.Tile[0], GWL_STYLE) & WS_TABSTOP) != 0, "The parent crumb cannot be reached with Tab\n");
    }
    Dc = GetDC(NULL);
    Title = CreateFontW(-DIP(28), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI Semibold");
    Old = SelectObject(Dc, Title);
    GetTextExtentPoint32W(Dc, L"System", 6, &Text);
    SelectObject(Dc, Old);
    DeleteObject(Title);
    ReleaseDC(NULL, Dc);
    Box = Crumbs.Box[0];
    Right = Box.right;
    ok(Box.left == Settings.Left - DIP(8) && Box.right - Box.left == Text.cx + DIP(16),
       "The System crumb spans %ld-%ld instead of the title text with 8 of padding from %ld\n", Box.left, Box.right,
       Settings.Left - DIP(8));
    Parent = InkContrast(Crumbs.Tile[0], 0, Box.right - Box.left, 0, Box.bottom - Box.top, Settings.Page, &First);
    ok(First >= DIP(8), "The System crumb text starts %ld into the crumb instead of after its 8 pixel padding\n", First);
    ok(InkContrast(Settings.Window, Right, Right + DIP(4), DIP(58), DIP(78), Settings.Page, &First) == 0 &&
           InkContrast(Settings.Window, Right + DIP(4), Right + DIP(24), DIP(58), DIP(78), Settings.Page, &First) > 0 &&
           InkContrast(Settings.Window, Right + DIP(24), Right + DIP(36), Box.top, Box.bottom, Settings.Page, &First) == 0,
       "The separator is not a 20 pixel chevron 4 after the crumb with the current page 12 after it\n");
    Current = InkContrast(Settings.Window, Right + DIP(36), Right + DIP(36 + 40), Box.top, Box.bottom, Settings.Page,
                          &First);
    ok(Current > 0 && Parent > 0 && Parent < Current,
       "The parent crumb ink contrast %ld is not below the current page's %ld (text-2 against text-1)\n", Parent, Current);

    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, WindowShown, Settings.Info.dwProcessId, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "The page changes could not be watched\n");
    if (!Hook)
        goto Done;
    ExpectShown(L"LiberNT Update ", NULL, TRUE);
    SendMessageW(Crumbs.Tile[0], WM_KEYDOWN, VK_RETURN, 1);
    ok(WaitShown() != NULL, "Enter on the System crumb did not open the System page\n");
    {
        ROWS Rows;
        INT Display;

        if (!MeasureSettings(&Settings))
            goto Done;
        ListRows(&Settings, &Rows);
        Display = FindRow(&Rows, L"Display");
        ok(Display >= 0, "The System page lists no Display row\n");
        if (Display < 0)
            goto Done;
        ExpectShown(L"System", NULL, FALSE);
        SendMessageW(Rows.Row[Display], BM_CLICK, 0, 0);
        ok(WaitShown() != NULL, "The Display page came back without its System crumb\n");
    }
    if (!ShownWindow)
        goto Done;
    {
        HWND Crumb = ShownWindow;

        ExpectShown(L"LiberNT Update ", NULL, TRUE);
        SendMessageW(Crumb, BM_CLICK, 0, 0);
        ok(WaitShown() != NULL, "Clicking the System crumb did not open the System page\n");
    }
Done:
    if (Hook)
        UnhookWinEvent(Hook);
    CloseSettings(&Settings);
}

#define ERASE_MARK RGB(255, 0, 255)

static HWND ErasedButton;
static COLORREF ErasePixel;
static UINT EraseDraws;

/* The Settings thread waits for this procedure before it draws, so the button shows what was painted until then */
static LRESULT CALLBACK
EraseParentProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_DRAWITEM && ((const DRAWITEMSTRUCT *)LParam)->hwndItem == ErasedButton)
    {
        ErasePixel = RowPixel(ErasedButton, 0, 0);
        EraseDraws++;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static VOID
TestCrumbErase(VOID)
{
    static const WCHAR Class[] = L"LiberNTSettingsErase";
    SETTINGS Settings;
    TILES Crumbs;
    HWND Parent = NULL;
    HBRUSH Brush;
    BOOL Moved = FALSE, Marked;
    RECT Box;
    HDC Dc;
    UINT Dpi;

    ErasePixel = CLR_INVALID;
    if (!OpenSettings(L"ms-settings:display", &Settings) || !Settings.Window)
        goto Done;
    Dpi = Settings.Dpi;
    ZeroMemory(&Crumbs, sizeof(Crumbs));
    Crumbs.Parent = Settings.Window;
    Crumbs.Top = DIP(50);
    Crumbs.Bottom = DIP(86);
    EnumChildWindows(Settings.Window, FindCrumb, (LPARAM)&Crumbs);
    ok(Crumbs.Count == 1, "The Display page shows %u parent crumbs\n", Crumbs.Count);
    if (Crumbs.Count != 1)
        goto Done;
    Parent = CreateHost(&Settings, Class, EraseParentProc);
    if (!Parent)
        goto Done;
    ErasedButton = Crumbs.Tile[0];
    Moved = SetParent(ErasedButton, Parent) == Settings.Window;
    ok(Moved, "The crumb could not be moved: %lu\n", GetLastError());
    if (!Moved)
        goto Done;
    ok(RedrawWindow(ErasedButton, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW),
       "The moved crumb could not be redrawn\n");
    Dc = GetDC(ErasedButton);
    Brush = CreateSolidBrush(ERASE_MARK);
    Marked = Dc && Brush && GetClientRect(ErasedButton, &Box) && !IsRectEmpty(&Box) && FillRect(Dc, &Box, Brush);
    if (Brush)
        DeleteObject(Brush);
    if (Dc)
        ReleaseDC(ErasedButton, Dc);
    Marked = Marked && RowPixel(ErasedButton, 0, 0) == ERASE_MARK;
    ok(Marked, "The crumb could not be marked\n");
    if (!Marked)
        goto Done;
    EraseDraws = 0;
    ok(RedrawWindow(ErasedButton, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW),
       "The marked crumb could not be redrawn\n");
    ok(EraseDraws > 0, "The crumb was not drawn\n");
    if (EraseDraws > 0)
        ok(ErasePixel == ERASE_MARK, "The crumb is filled with %06lx before it is drawn\n", ErasePixel);
Done:
    if (Moved)
        ok(SetParent(ErasedButton, Settings.Window) == Parent && GetParent(ErasedButton) == Settings.Window,
           "The crumb could not be put back: %lu\n", GetLastError());
    CloseSettings(&Settings);
    ErasedButton = NULL;
    if (Parent)
        DestroyHost(Parent, Class);
}

static VOID
TestHeroMargin(VOID)
{
    SETTINGS Settings;
    ROWS Rows;
    LONG Bottom;
    UINT Dpi;

    if (!OpenSettings(L"ms-settings:accounts", &Settings) || !Settings.Window)
        goto Done;
    Dpi = Settings.Dpi;
    Bottom = HeroBottom(&Settings);
    ListRows(&Settings, &Rows);
    ok(Rows.Count >= 1, "The Accounts page shows %u rows\n", Rows.Count);
    if (!Rows.Count)
        goto Done;
    ok(Rows.Box[0].top == Bottom + DIP(24) + DIP(20) + DIP(8),
       "The titled group after the header card starts %ld below it instead of the collapsed 24 margin, a 20 pixel title "
       "and 8\n", Rows.Box[0].top - Bottom);
    ok(Bottom - DIP(112) >= DIP(40 + 48), "The Accounts header card is %ld pixels tall, less than its padded 48 orb\n",
       Bottom - DIP(112));
    {
        HDC Dc = GetDC(Settings.Window);
        LONG Middle = (DIP(112) + Bottom) / 2;
        COLORREF Card = GetPixel(Dc, Settings.Left + DIP(12), Middle);

        ok(GetPixel(Dc, Settings.Left + DIP(22), Middle) == Card && GetPixel(Dc, Settings.Left + DIP(28), Middle) != Card &&
               GetPixel(Dc, Settings.Left + DIP(68), Middle) != Card &&
               GetPixel(Dc, Settings.Left + DIP(74), Middle) == Card &&
               GetPixel(Dc, Settings.Left + DIP(90), Middle) == Card,
           "The Accounts header orb is not the 48 pixel circle at 24 with 20 before the text\n");
        ReleaseDC(Settings.Window, Dc);
    }
Done:
    CloseSettings(&Settings);
}

static VOID
CheckNeutralText(HWND Window, PCSTR Name, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    HDC Dc = GetDC(Window);
    LONG Tinted = 0, Light = 0, Dark = 255;

    for (LONG Y = Top; Y < Bottom; Y++)
    {
        for (LONG X = Left; X < Right; X++)
        {
            COLORREF Color = GetPixel(Dc, X, Y);
            LONG Red = GetRValue(Color), Green = GetGValue(Color), Blue = GetBValue(Color);

            Tinted += Color == CLR_INVALID || max(Red, max(Green, Blue)) - min(Red, min(Green, Blue)) > 1;
            Light = max(Light, Green);
            Dark = min(Dark, Green);
        }
    }
    ReleaseDC(Window, Dc);
    ok(Light - Dark > 64 && !Tinted, "The %s spans %ld to %ld with %ld tinted pixels\n", Name, Dark, Light, Tinted);
}

static PBYTE
TextBitmap(HDC *Dc, HBITMAP *Bitmap, HGDIOBJ *Old, LONG Width, LONG Height)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB } };
    PVOID Bits = NULL;

    *Dc = CreateCompatibleDC(NULL);
    *Bitmap = CreateDIBSection(*Dc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    *Old = SelectObject(*Dc, *Bitmap);
    return Bits;
}

static LONG
NeutralAt(const BYTE *Bits, LONG Width, LONG Height, LONG X, LONG Y, COLORREF Back)
{
    const BYTE *Pixel;

    if (X < 0 || Y < 0 || X >= Width || Y >= Height)
        return GetGValue(Back);
    Pixel = Bits + ((SIZE_T)Y * Width + X) * 4;
    return (Pixel[0] + Pixel[1] + Pixel[2] + 1) / 3;
}

static BOOL
InkBox(const BYTE *Bits, LONG Width, LONG Height, LONG Top, LONG Bottom, COLORREF Back, RECT *Box)
{
    SetRect(Box, Width, Bottom, -1, -1);
    for (LONG Y = Top; Y < Bottom; Y++)
    {
        for (LONG X = 0; X < Width; X++)
        {
            if (labs(NeutralAt(Bits, Width, Height, X, Y, Back) - GetGValue(Back)) <= 1)
                continue;
            Box->left = min(Box->left, X);
            Box->top = min(Box->top, Y);
            Box->right = max(Box->right, X + 1);
            Box->bottom = max(Box->bottom, Y + 1);
        }
    }
    return Box->right > Box->left;
}

static LONG
TextMismatch(const BYTE *Seen, LONG Top, LONG Bottom, const BYTE *Drawn, LONG ShiftX, LONG ShiftY, LONG Width,
             LONG Height, COLORREF Back)
{
    LONG Mismatch = 0;

    for (LONG Y = Top; Y < Bottom; Y++)
    {
        for (LONG X = 0; X < Width; X++)
        {
            const BYTE *Pixel = Seen + ((SIZE_T)Y * Width + X) * 4;
            LONG Mean = NeutralAt(Drawn, Width, Height, X - ShiftX, Y - ShiftY, Back);

            Mismatch += labs(Pixel[0] - Mean) > 1 || labs(Pixel[1] - Mean) > 1 || labs(Pixel[2] - Mean) > 1;
        }
    }
    return Mismatch;
}

static VOID
CheckClearTypeTitle(HWND Row, UINT Dpi, LONG Left, LONG Right, LONG Height, COLORREF Back)
{
    static const BYTE Qualities[] = { CLEARTYPE_QUALITY, ANTIALIASED_QUALITY };
    WCHAR Title[128] = L"";
    LONG Width = Right - Left, Top = -1, Bottom = -1, Best[2] = { MAXLONG, MAXLONG };
    HDC Window, Shot, Plain;
    HBITMAP ShotMap, PlainMap;
    HGDIOBJ OldShot, OldPlain;
    PBYTE Seen, Drawn;
    RECT Shown;

    GetWindowTextW(Row, Title, _countof(Title));
    Seen = TextBitmap(&Shot, &ShotMap, &OldShot, Width, Height);
    Drawn = TextBitmap(&Plain, &PlainMap, &OldPlain, Width, Height);
    if (!Seen || !Drawn || !Title[0])
    {
        ok(FALSE, "The row title '%ls' could not be compared with GDI text\n", Title);
        goto Done;
    }
    Window = GetDC(Row);
    BitBlt(Shot, 0, 0, Width, Height, Window, Left, 0, SRCCOPY);
    ReleaseDC(Row, Window);
    GdiFlush();
    for (LONG Y = DIP(4); Y < Height - DIP(4) && Bottom < 0; Y++)
    {
        RECT Line;

        if (InkBox(Seen, Width, Height, Y, Y + 1, Back, &Line))
            Top = Top < 0 ? Y : Top;
        else if (Top >= 0)
            Bottom = Y;
    }
    if (Bottom < 0 || !InkBox(Seen, Width, Height, Top, Bottom, Back, &Shown))
    {
        ok(FALSE, "The row title '%ls' has no line of its own above the description\n", Title);
        goto Done;
    }
    for (UINT q = 0; q < _countof(Qualities); q++)
    {
        HFONT Font = CreateFontW(-DIP(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, Qualities[q], DEFAULT_PITCH | FF_SWISS, L"Segoe UI Variable Text");
        HGDIOBJ OldFont = SelectObject(Plain, Font);
        HBRUSH Brush = CreateSolidBrush(Back);

        SetBkMode(Plain, TRANSPARENT);
        for (LONG Grey = 0; Grey < 128 && Best[q]; Grey++)
        {
            RECT Fill = { 0, 0, Width, Height }, Expected;

            FillRect(Plain, &Fill, Brush);
            SetTextColor(Plain, RGB(Grey, Grey, Grey));
            DrawTextW(Plain, Title, -1, &Fill, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);
            GdiFlush();
            if (!InkBox(Drawn, Width, Height, 0, Height, Back, &Expected))
                continue;
            for (LONG Shift = 0; Shift < 9; Shift++)
                Best[q] = min(Best[q], TextMismatch(Seen, Top, Bottom, Drawn, Shown.left - Expected.left + Shift % 3 - 1,
                                                    Shown.top - Expected.top + Shift / 3 - 1, Width, Height, Back));
        }
        DeleteObject(Brush);
        SelectObject(Plain, OldFont);
        DeleteObject(Font);
    }
    ok(Best[0] == 0, "The row title '%ls' differs in %ld pixels from the neutral grey of ClearType text, and in %ld "
       "from grayscale text\n", Title, Best[0], Best[1]);
Done:
    SelectObject(Shot, OldShot);
    DeleteObject(ShotMap);
    DeleteDC(Shot);
    SelectObject(Plain, OldPlain);
    DeleteObject(PlainMap);
    DeleteDC(Plain);
}

static VOID
TestNetworkText(VOID)
{
    SETTINGS Settings;

    if (OpenSettings(L"ms-settings:network", &Settings) && Settings.Window)
    {
        UINT Dpi = Settings.Dpi;

        CheckNeutralText(Settings.Window, "Network title", Settings.Left, DIP(52), Settings.Left + DIP(120), DIP(86));
    }
    CloseSettings(&Settings);
}

static VOID
TestSystemRows(VOID)
{
    SETTINGS Settings;
    ROWS Rows;
    UINT Dpi;

    if (!OpenSettings(L"ms-settings:system", &Settings) || !Settings.Window)
        goto Done;
    Dpi = Settings.Dpi;
    ListRows(&Settings, &Rows);
    ok(Rows.Count >= 4, "The System page shows %u clickable rows instead of the drive and the page links\n", Rows.Count);
    if (Rows.Count < 4)
        goto Done;
    ok(Rows.Box[0].top > HeroBottom(&Settings) + DIP(4), "The first clickable row at %ld is not below the Earzu sections\n",
       Rows.Box[0].top);
    ok(Rows.Box[0].bottom - Rows.Box[0].top == DIP(84), "The system drive row is %ld pixels tall instead of 84 with its bar\n",
       Rows.Box[0].bottom - Rows.Box[0].top);
    if (Dpi == 96)
    {
        HDC Dc = GetDC(Settings.Window);
        LONG X = (Settings.Left + Settings.Right) / 2;
        COLORREF Near = GetPixel(Dc, X, HeroBottom(&Settings)), Far = GetPixel(Dc, X, HeroBottom(&Settings) + 1);
        COLORREF Above = GetPixel(Dc, X, 111);

        ReleaseDC(Settings.Window, Dc);
        ok(Shaded(Above, Settings.Page, 1, 0), "Above the header card the page reads 0x%06lx, not Chrome's 0 0 1px "
           "#00000012 card shadow over 0x%06lx\n", Above, Settings.Page);
        ok(Shaded(Near, Settings.Page, 13, 1), "Below the header card the page reads 0x%06lx, not Chrome's 0 1px 2px "
           "and 0 0 1px #00000012 card shadow over 0x%06lx\n", Near, Settings.Page);
        ok(Shaded(Far, Settings.Page, 4, 0), "Two pixels below the header card the page reads 0x%06lx, not Chrome's "
           "card shadow over 0x%06lx\n", Far, Settings.Page);
    }
    {
        HWND Bar = FindWindowExW(Settings.Window, NULL, L"ScrollBar", NULL), Link = Rows.Row[1];
        RECT Client, Box;

        GetClientRect(Settings.Window, &Client);
        for (UINT Step = 0; Bar && IsWindowVisible(Bar) && Step < 64; Step++)
        {
            GetWindowRect(Link, &Box);
            MapWindowPoints(NULL, Settings.Window, (POINT *)&Box, 2);
            if (Box.top >= DIP(120) && Box.bottom + DIP(66) <= Client.bottom)
                break;
            SendMessageW(Settings.Window, WM_VSCROLL, MAKEWPARAM(SB_LINEDOWN, 0), (LPARAM)Bar);
        }
        ListRows(&Settings, &Rows);
        RedrawWindow(Settings.Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    }
    for (UINT i = 1; i < Rows.Count; i++)
    {
        ok(Rows.Box[i].bottom - Rows.Box[i].top == DIP(64), "Link row %u is %ld pixels tall instead of 64\n", i,
           Rows.Box[i].bottom - Rows.Box[i].top);
        if (i > 1)
            ok(Rows.Box[i].top == Rows.Box[i - 1].bottom + DIP(2), "Link row %u starts %ld below row %u instead of 2\n",
               i, Rows.Box[i].top - Rows.Box[i - 1].bottom, i - 1);
    }
    {
        HWND First = Rows.Row[1], Second = Rows.Row[2];
        LONG Width = Rows.Box[1].right - Rows.Box[1].left, Height = Rows.Box[1].bottom - Rows.Box[1].top;
        COLORREF Back = RowPixel(First, DIP(8), Height / 2);

        ok(RowPixel(First, 1, 1) == Settings.Page, "The first link row's top corner is not rounded by 10\n");
        ok(RowPixel(First, 1, Height - 2) != Settings.Page, "The first link row's bottom corner is rounded\n");
        ok(RowPixel(Second, 1, 1) != Settings.Page, "A middle row's top corner is rounded by more than 3\n");
        ok(!ColumnsInked(First, 2, DIP(16), DIP(12), Height - DIP(12), Back), "The row draws in its 16 pixel padding\n");
        ok(ColumnsInked(First, DIP(16), DIP(36), DIP(12), Height - DIP(12), Back), "The row icon is not at 16\n");
        ok(!ColumnsInked(First, DIP(37), DIP(52), DIP(12), Height - DIP(12), Back),
           "The row draws between its icon and its text\n");
        ok(ColumnsInked(First, DIP(52), DIP(60), DIP(12), Height - DIP(12), Back), "The row text does not start at 52\n");
        CheckNeutralText(First, "System row", DIP(52), DIP(12), DIP(112), Height - DIP(12));
        CheckClearTypeTitle(First, Dpi, DIP(52), Width - DIP(40), Height, Back);
        ok(ColumnsInked(First, Width - DIP(32), Width - DIP(16), DIP(12), Height - DIP(12), Back),
           "The navigation row has no chevron before its 16 pixel padding\n");
        ok(!ColumnsInked(First, Width - DIP(16), Width - 2, DIP(12), Height - DIP(12), Back),
           "The row draws in its right padding\n");
    }
Done:
    CloseSettings(&Settings);
}

static VOID
TestGroupTitle(VOID)
{
    SETTINGS Settings;
    ROWS Rows;
    UINT Dpi;
    INT Last, Link;
    UINT Try;
    BOOL Stable = FALSE;
    COLORREF LastBottom, LinkTop, LinkBottom;

    if (!OpenSettings(L"ms-settings:apps", &Settings) || !Settings.Window)
        goto Done;
    Dpi = Settings.Dpi;
    Last = 2;
    Link = 3;
    /* A device or settings change makes the app create its rows again */
    for (Try = 0; Try < 10 && !Stable; Try++)
    {
        if (!SendMessageTimeoutW(Settings.Window, WM_NULL, 0, 0, SMTO_NORMAL, GUARD_TIME, NULL))
        {
            ok(0, "The Settings window does not answer: %lu\n", GetLastError());
            goto Done;
        }
        ListRows(&Settings, &Rows);
        if (Rows.Count != 4)
            continue;
        LastBottom = RowPixel(Rows.Row[Last], 1, Rows.Box[Last].bottom - Rows.Box[Last].top - 2);
        LinkTop = RowPixel(Rows.Row[Link], 1, 1);
        LinkBottom = RowPixel(Rows.Row[Link], 1, Rows.Box[Link].bottom - Rows.Box[Link].top - 2);
        Stable = IsWindow(Rows.Row[Last]) && IsWindow(Rows.Row[Link]);
    }
    ok(Rows.Count == 4, "The Apps page shows %u full rows instead of three pages and a link\n", Rows.Count);
    if (Rows.Count != 4)
        goto Done;
    ok(Stable, "The rows were created again during each of %u reads\n", Try);
    if (!Stable)
        goto Done;
    ok(Rows.Box[0].top == DIP(112), "The first group starts at %ld instead of 112\n", Rows.Box[0].top);
    ok(Rows.Box[Link].top == Rows.Box[Last].bottom + DIP(24) + DIP(20) + DIP(8),
       "A titled group starts %ld below the previous group instead of 24 + a 20 pixel title + 8\n",
       Rows.Box[Link].top - Rows.Box[Last].bottom);
    ok(LastBottom == Settings.Page,
       "The last row's bottom corner is not rounded by 10\n");
    ok(LinkTop == Settings.Page && LinkBottom == Settings.Page,
       "A group of one row is not rounded by 10 at both ends: 0x%06lx and 0x%06lx on the page 0x%06lx\n", LinkTop,
       LinkBottom, Settings.Page);
    {
        HDC Dc = GetDC(Settings.Window);
        LONG X, Y, First = -1, Final = -1, Column = -1;

        for (Y = Rows.Box[Last].bottom + 1; Y < Rows.Box[Link].top - 1; Y++)
        {
            for (X = Settings.Left; X < Settings.Left + DIP(160); X++)
            {
                if (GetPixel(Dc, X, Y) == Settings.Page)
                    continue;
                if (First < 0)
                    First = Y;
                Final = Y;
                if (Column < 0 || X < Column)
                    Column = X;
            }
        }
        ReleaseDC(Settings.Window, Dc);
        ok(First >= Rows.Box[Last].bottom + DIP(24) && Final < Rows.Box[Last].bottom + DIP(44),
           "The group title is drawn from %ld to %ld instead of in the 20 pixels after a 24 pixel margin from %ld\n",
           First, Final, Rows.Box[Last].bottom);
        ok(Column >= Settings.Left + DIP(4) && Column < Settings.Left + DIP(10),
           "The group title starts at %ld instead of 4 right of %ld\n", Column, Settings.Left);
    }
Done:
    CloseSettings(&Settings);
}

static VOID
TestContentGutter(VOID)
{
    ANIMATIONINFO Saved = { sizeof(Saved) }, Still = { sizeof(Still), 0 };
    SETTINGS Settings;
    HWND Bar = NULL, Tree;
    RECT Client, Box, TreeBox;
    UINT Dpi;

    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Saved), &Saved, 0);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Still), &Still, 0);
    if (!OpenSettings(L"ms-settings:display", &Settings) || !Settings.Window)
        goto Done;
    if (!ShrinkSettings(&Settings))
        goto Done;
    Dpi = Settings.Dpi;
    GetClientRect(Settings.Window, &Client);
    while ((Bar = FindWindowExW(Settings.Window, Bar, L"ScrollBar", NULL)) != NULL && !IsWindowVisible(Bar))
        ;
    ok(Bar != NULL, "The Display page shows no content scrollbar\n");
    if (Bar)
    {
        GetWindowRect(Bar, &Box);
        MapWindowPoints(NULL, Settings.Window, (POINT *)&Box, 2);
        ok(Box.right == Client.right && Box.right - Box.left == GetSystemMetricsForDpi(SM_CXVSCROLL, Dpi),
           "The content scrollbar spans %ld to %ld instead of a %d pixel gutter at the pane's right edge %ld\n", Box.left,
           Box.right, GetSystemMetricsForDpi(SM_CXVSCROLL, Dpi), Client.right);
        ok(Settings.Right == Box.left - DIP(44) || Settings.Right - Settings.Left == DIP(800),
           "The content column ends at %ld instead of 44 before the scrollbar gutter at %ld\n", Settings.Right, Box.left);
    }
    Tree = FindWindowExW(Settings.Window, NULL, L"SysTreeView32", NULL);
    ok(Tree != NULL, "The navigation list is missing\n");
    if (Tree && (GetWindowLongW(Tree, GWL_STYLE) & WS_VSCROLL))
    {
        LONG Y = DIP(19), X, Right = -1, Row = (LONG)SendMessageW(Tree, TVM_GETITEMHEIGHT, 0, 0);
        COLORREF Last = CLR_INVALID, Below = CLR_INVALID;
        RECT TreeClient;
        HWND Backdrop;
        POINT Origin = { 0, 0 };
        HDC Dc;

        GetWindowRect(Tree, &TreeBox);
        MapWindowPoints(NULL, Settings.Window, (POINT *)&TreeBox, 2);
        GetClientRect(Tree, &TreeClient);
        SetWindowPos(Settings.Window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        /* The navigation list is glass: one plain colour behind the window keeps its rows comparable */
        Backdrop = PlaceBackdrop(Settings.Window, DIP(100));
        if (!Backdrop)
            goto Done;
        RedrawWindow(Tree, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        if (!WaitForFrames())
        {
            DestroyWindow(Backdrop);
            goto Done;
        }
        ClientToScreen(Tree, &Origin);
        Dc = GetDC(NULL);
        for (X = 0; X < TreeClient.right; X++)
        {
            COLORREF Selected = GetPixel(Dc, Origin.x + X, Origin.y + Y), Plain = GetPixel(Dc, Origin.x + X, Origin.y + Y + Row);

            if (labs((LONG)GetRValue(Selected) - GetRValue(Plain)) + labs((LONG)GetGValue(Selected) - GetGValue(Plain)) +
                    labs((LONG)GetBValue(Selected) - GetBValue(Plain)) > 20)
            {
                Right = X;
                Last = Selected;
                Below = Plain;
            }
        }
        ReleaseDC(NULL, Dc);
        ok(TreeBox.left + Right + 1 == DIP(248) - GetSystemMetricsForDpi(SM_CXVSCROLL, Dpi) - DIP(8),
           "The selected navigation item ends at %ld instead of 8 before the scrollbar gutter, with 0x%06lx over 0x%06lx\n",
           TreeBox.left + Right + 1, Last, Below);
        DestroyWindow(Backdrop);
    }
Done:
    CloseSettings(&Settings);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0);
}

static INT
WrappedText(PCWSTR Text, UINT Dpi, INT Size, LONG Width)
{
    HDC Dc = GetDC(NULL);
    HFONT Font = CreateFontW(-DIP(Size), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI Variable Text");
    HGDIOBJ Old = SelectObject(Dc, Font);
    PCWSTR Start = Text, End = Text;
    INT Lines = 1;

    while (*End)
    {
        PCWSTR Next = End;
        SIZE Size;

        while (*Next == L' ')
            Next++;
        while (*Next && *Next != L' ')
            Next++;
        GetTextExtentPoint32W(Dc, Start, (INT)(Next - Start), &Size);
        if (Size.cx > Width && End != Start)
        {
            Lines++;
            Start = End;
            while (*Start == L' ')
                Start++;
            continue;
        }
        End = Next;
    }
    SelectObject(Dc, Old);
    DeleteObject(Font);
    ReleaseDC(NULL, Dc);
    return Lines;
}

static INT
WrappedLines(PCWSTR Text, UINT Dpi, LONG Width)
{
    return WrappedText(Text, Dpi, 12, Width);
}

static VOID
TestGroupSpacing(VOID)
{
    static const PCWSTR Effects[] = { L"Glass and acrylic surfaces show what is behind them",
                                      L"Windows open, close and minimize with motion",
                                      L"Soft shadows around windows and menus",
                                      L"Apps that ask for it get a blurred backdrop" };
    SETTINGS Settings;
    ROWS Rows;
    UINT Dpi, i;
    INT Background, Taskbar, Lock, Fonts;
    LONG Toggles = 0, Style = 0;
    HWND Combo = NULL;
    RECT Box;

    if (!OpenSettings(L"ms-settings:personalization", &Settings) || !Settings.Window)
        goto Done;
    Dpi = Settings.Dpi;
    ListRows(&Settings, &Rows);
    Background = FindRow(&Rows, L"Background");
    Taskbar = FindRow(&Rows, L"Taskbar");
    Lock = FindRow(&Rows, L"Lock screen");
    Fonts = FindRow(&Rows, L"Fonts");
    ok(Background >= 0 && Taskbar >= 0 && Lock >= 0 && Fonts >= 0, "Personalization misses a navigation row\n");
    if (Background < 0 || Taskbar < 0 || Lock < 0 || Fonts < 0)
        goto Done;
    ok(Rows.Box[Lock].top == Rows.Box[Taskbar].bottom + DIP(24),
       "A group without a title starts %ld below the previous group instead of 24\n",
       Rows.Box[Lock].top - Rows.Box[Taskbar].bottom);
    ok(Rows.Box[Fonts].top == Rows.Box[Lock].bottom + DIP(2), "Rows of a group are %ld apart instead of 2\n",
       Rows.Box[Fonts].top - Rows.Box[Lock].bottom);
    for (i = 0; i < _countof(Effects); i++)
        Toggles += max(DIP(64), DIP(12 + 20 + 1 + 12) +
                                    WrappedLines(Effects[i], Dpi, Settings.Right - DIP(16 + 44 + 16) - Settings.Left - DIP(52)) *
                                        DIP(16));
    while ((Combo = FindWindowExW(Settings.Window, Combo, L"ComboBox", NULL)) != NULL)
    {
        GetWindowRect(Combo, &Box);
        MapWindowPoints(NULL, Settings.Window, (POINT *)&Box, 2);
        if (Box.top > Rows.Box[Background].bottom && Box.bottom < Rows.Box[Taskbar].top)
            Style = max(DIP(64), DIP(12 + 20 + 1 + 12) + WrappedLines(L"Design of the taskbar and the start menu", Dpi,
                                                                      Box.left - DIP(16) - Settings.Left - DIP(52)) *
                                                             DIP(16));
    }
    ok(Style != 0, "The Taskbar style drop-down is not between the Background and Taskbar rows\n");
    ok(Rows.Box[Taskbar].top == Rows.Box[Background].bottom + 2 * (DIP(24) + DIP(20) + DIP(8)) + Toggles + Style + 4 * DIP(2),
       "Five rows and two titled groups take %ld pixels instead of %ld for the rows, 2 between rows and 52 per title\n",
       Rows.Box[Taskbar].top - Rows.Box[Background].bottom, Toggles + Style);
Done:
    CloseSettings(&Settings);
}

static VOID
TestWrappedTitle(VOID)
{
    static const WCHAR Title[] = L"Pressing the power button will make my PC";
    SETTINGS Settings;
    HWND Combo = NULL, Select = NULL;
    RECT Box;
    LONG Middle, Top, Bottom, Column;
    INT TitleLines;
    HDC Dc;
    UINT Dpi;

    if (!OpenSettings(L"ms-settings:powersleep", &Settings) || !Settings.Window)
        goto Done;
    if (!ShrinkSettings(&Settings))
        goto Done;
    Dpi = Settings.Dpi;
    while (!Select && (Combo = FindWindowExW(Settings.Window, Combo, L"ComboBox", NULL)) != NULL)
    {
        WCHAR First[64] = L"";

        if (SendMessageW(Combo, CB_GETCOUNT, 0, 0) == 4 && SendMessageW(Combo, CB_GETLBTEXTLEN, 0, 0) < _countof(First) &&
            SendMessageW(Combo, CB_GETLBTEXT, 0, (LPARAM)First) > 0 && !lstrcmpW(First, L"Do nothing"))
            Select = Combo;
    }
    ok(Select != NULL, "The Power page shows no power button drop-down\n");
    if (!Select)
        goto Done;
    GetWindowRect(Select, &Box);
    MapWindowPoints(NULL, Settings.Window, (POINT *)&Box, 2);
    Column = Box.left - DIP(16) - (Settings.Left + DIP(52));
    TitleLines = WrappedText(Title, Dpi, 14, Column);
    ok(TitleLines >= 2, "The power button title fits on %d line\n", TitleLines);
    Middle = (Box.top + Box.bottom) / 2;
    Dc = GetDC(Settings.Window);
    for (Top = Middle; Top > 0 && GetPixel(Dc, Settings.Left + DIP(10), Top - 1) != Settings.Page; Top--)
        ;
    for (Bottom = Middle; Bottom < Middle + DIP(200) && GetPixel(Dc, Settings.Left + DIP(10), Bottom) != Settings.Page;
         Bottom++)
        ;
    ReleaseDC(Settings.Window, Dc);
    ok(Bottom - Top == max(DIP(64), DIP(12) + TitleLines * DIP(20) + DIP(12)),
       "The power button row is %ld high instead of 12 + %d title lines of 20 + 12\n", Bottom - Top, TitleLines);
Done:
    CloseSettings(&Settings);
}

/* The theme rows at the top of the Taskbar page can push the rows under test out of the window */
static VOID
ShowControl(HWND Window, HWND Control)
{
    HWND Bar = NULL;
    RECT Client, Box = { 0 }, Last;

    while ((Bar = FindWindowExW(Window, Bar, L"ScrollBar", NULL)) != NULL && !IsWindowVisible(Bar))
        ;
    if (!Bar)
        return;
    GetClientRect(Window, &Client);
    do
    {
        Last = Box;
        GetWindowRect(Control, &Box);
        MapWindowPoints(NULL, Window, (POINT *)&Box, 2);
        if (Box.bottom + (Box.bottom - Box.top) * 2 <= Client.bottom || EqualRect(&Box, &Last))
            break;
        SendMessageW(Window, WM_VSCROLL, SB_LINEDOWN, (LPARAM)Bar);
        UpdateWindow(Window);
    } while (TRUE);
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
}

static VOID
TestWrappedDetail(VOID)
{
    static const WCHAR Detail[] = L"Open the Start menu in the middle of the screen instead of at the left edge";
    SETTINGS Settings;
    HWND Switch;
    RECT Box;
    LONG Middle, Top, Bottom, TextTop, X, Y, Ink = 0, Stray = 0;
    INT Lines;
    HDC Dc;
    COLORREF Card;
    UINT Dpi;

    if (!OpenSettings(L"ms-settings:taskbar", &Settings) || !Settings.Window)
        goto Done;
    if (!ShrinkSettings(&Settings))
        goto Done;
    Dpi = Settings.Dpi;
    Switch = FindWindowExW(Settings.Window, NULL, L"Button", L"Centre the Start menu");
    ok(Switch != NULL, "The Taskbar page has no Start menu switch\n");
    if (!Switch)
        goto Done;
    ShowControl(Settings.Window, Switch);
    GetWindowRect(Switch, &Box);
    MapWindowPoints(NULL, Settings.Window, (POINT *)&Box, 2);
    Lines = WrappedLines(Detail, Dpi, Box.left - DIP(16) - (Settings.Left + DIP(52)));
    ok(Lines >= 2, "The Start menu description fits on %d line\n", Lines);
    Middle = (Box.top + Box.bottom) / 2;
    Dc = GetDC(Settings.Window);
    for (Top = Middle; Top > 0 && GetPixel(Dc, Settings.Left + DIP(10), Top - 1) != Settings.Page; Top--)
        ;
    for (Bottom = Middle; Bottom < Middle + DIP(200) && GetPixel(Dc, Settings.Left + DIP(10), Bottom) != Settings.Page;
         Bottom++)
        ;
    ok(Bottom - Top == max(DIP(64), DIP(12 + 20 + 1) + Lines * DIP(16) + DIP(12)),
       "The Start menu row is %ld high instead of 12 + 20 + 1 + %d lines of 16 + 12\n", Bottom - Top, Lines);
    Card = GetPixel(Dc, Settings.Left + DIP(44), Top + DIP(4));
    TextTop = (Top + Bottom - DIP(21) - Lines * DIP(16)) / 2;
    for (Y = TextTop + DIP(21) + (Lines - 1) * DIP(16); Y < TextTop + DIP(21) + Lines * DIP(16); Y++)
    {
        for (X = Settings.Left + DIP(52); X < Box.left - DIP(16); X++)
            Ink += GetPixel(Dc, X, Y) != Card;
    }
    for (Y = TextTop + DIP(21) + Lines * DIP(16); Y < Bottom - DIP(2); Y++)
    {
        for (X = Settings.Left + DIP(52); X < Box.left - DIP(16); X++)
            Stray += GetPixel(Dc, X, Y) != Card;
    }
    ReleaseDC(Settings.Window, Dc);
    ok(Ink > 0, "Nothing is drawn on line %d of the Start menu description\n", Lines);
    ok(Stray == 0, "%ld pixels are drawn below the last line of the Start menu description\n", Stray);
Done:
    CloseSettings(&Settings);
}

static DWORD
SetMode(PCWSTR Value, DWORD Light)
{
    DWORD Old = 1, Size = sizeof(Old);
    HKEY Key;

    RegGetValueW(HKEY_CURRENT_USER, PERSONALIZE_KEY, Value, RRF_RT_REG_DWORD, NULL, &Old, &Size);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, PERSONALIZE_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) == ERROR_SUCCESS)
    {
        RegSetValueExW(Key, Value, 0, REG_DWORD, (const BYTE *)&Light, sizeof(Light));
        RegCloseKey(Key);
    }
    return Old;
}

START_TEST(SettingsRows)
{
    WCHAR Global[MAX_PATH];
    DWORD Apps, System;

    BeginBuiltinTheme(Global, sizeof(Global));
    Apps = SetMode(L"AppsUseLightTheme", 1);
    System = SetMode(L"SystemUsesLightTheme", 1);
    TestSystemRows();
    TestGroupTitle();
    TestGroupSpacing();
    TestWrappedDetail();
    TestContentGutter();
    TestWrappedTitle();
    SetMode(L"AppsUseLightTheme", 0);
    SetMode(L"SystemUsesLightTheme", 0);
    TestNetworkText();
    SetMode(L"AppsUseLightTheme", Apps);
    SetMode(L"SystemUsesLightTheme", System);
    EndBuiltinTheme(Global);
}

START_TEST(SettingsHero)
{
    DWORD Apps = SetMode(L"AppsUseLightTheme", 1), System = SetMode(L"SystemUsesLightTheme", 1);

    TestSystemHero();
    TestHeroMargin();
    SetMode(L"AppsUseLightTheme", Apps);
    SetMode(L"SystemUsesLightTheme", System);
}

START_TEST(SettingsCrumbs)
{
    DWORD Apps = SetMode(L"AppsUseLightTheme", 1), System = SetMode(L"SystemUsesLightTheme", 1);

    TestCrumbHover();
    TestBreadcrumb();
    TestCrumbErase();
    SetMode(L"AppsUseLightTheme", Apps);
    SetMode(L"SystemUsesLightTheme", System);
}

static LONG
InkDistance(COLORREF A, COLORREF B)
{
    return labs((LONG)GetRValue(A) - GetRValue(B)) + labs((LONG)GetGValue(A) - GetGValue(B)) +
           labs((LONG)GetBValue(A) - GetBValue(B));
}

static BOOL CALLBACK
FindVisibleCombo(HWND Window, LPARAM Param)
{
    WCHAR Class[32];

    if (IsWindowVisible(Window) && GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpW(Class, WC_COMBOBOXW))
    {
        *(HWND *)Param = Window;
        return FALSE;
    }
    return TRUE;
}

static VOID
CheckNavSelection(PCWSTR Theme, BOOL Highlight, BOOL Exact)
{
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI * PFN_CLEAR)(VOID);
    typedef HRESULT(WINAPI * PFN_COLORS)(PLNT_SHELL_COLORS);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    PFN_COLORS pColors = Engine ? (PFN_COLORS)GetProcAddress(Engine, "LntThemeGetShellColors") : NULL;
    LNT_SHELL_COLORS Colors;
    WCHAR Global[MAX_PATH];
    DWORD Size = sizeof(Global);
    BOOL Had = RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Global,
                            &Size) == ERROR_SUCCESS;
    ANIMATIONINFO Saved = { sizeof(Saved) }, Still = { sizeof(Still), 0 };
    SETTINGS Settings;
    HWND Tree;
    UINT Dpi = 96;

    if (!pApply || !pClear || !pColors)
    {
        skip("The theme engine is not available\n");
        return;
    }
    ZeroMemory(&Colors, sizeof(Colors));
    ok(pApply(Theme) == S_OK, "The global theme '%ls' could not be applied\n", Theme);
    ok(pColors(&Colors) == S_OK, "The shell colours of '%ls' could not be read\n", Theme);
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Saved), &Saved, 0);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Still), &Still, 0);
    if (OpenSettings(L"ms-settings:display", &Settings) && Settings.Window)
    {
        SetWindowPos(Settings.Window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        HTREEITEM Item, Row = NULL;
        RECT Box;
        LONG Index = 0;

        Dpi = Settings.Dpi;
        Tree = FindWindowExW(Settings.Window, NULL, L"SysTreeView32", NULL);
        Item = Tree ? (HTREEITEM)SendMessageW(Tree, TVM_GETNEXTITEM, TVGN_CARET, 0) : NULL;
        if (Item)
        {
            Row = (HTREEITEM)SendMessageW(Tree, TVM_GETNEXTITEM, TVGN_FIRSTVISIBLE, 0);
            while (Row && Row != Item)
            {
                Row = (HTREEITEM)SendMessageW(Tree, TVM_GETNEXTITEM, TVGN_NEXTVISIBLE, (LPARAM)Row);
                Index++;
            }
        }
        ok(Item && Row == Item, "Under %ls the navigation list shows no selected item\n", Theme);
        if (Item && Row == Item)
        {
            GetClientRect(Tree, &Box);
            Box.top = Index * (LONG)SendMessageW(Tree, TVM_GETITEMHEIGHT, 0, 0);
            Box.bottom = Box.top + (LONG)SendMessageW(Tree, TVM_GETITEMHEIGHT, 0, 0);

            LONG X, Y = (Box.top + Box.bottom - DIP(2)) / 2, Far = -1;
            COLORREF Fill, Ink = CLR_INVALID;
            HDC Dc;

            RedrawWindow(Tree, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
            Dc = GetDC(Tree);
            Fill = GetPixel(Dc, Box.left + DIP(6), Y);
            for (X = Box.left + DIP(42); X < Box.right - DIP(8); X++)
            {
                LONG Row;

                for (Row = Box.top + DIP(4); Row < Box.bottom - DIP(6); Row++)
                {
                    COLORREF Pixel = GetPixel(Dc, X, Row);

                    if (Pixel != CLR_INVALID && InkDistance(Pixel, Fill) > Far)
                    {
                        Far = InkDistance(Pixel, Fill);
                        Ink = Pixel;
                    }
                }
            }
            ReleaseDC(Tree, Dc);
            if (Highlight)
            {
                ok(Fill == Colors.Accent,
                   "Under %ls the selected navigation item is 0x%06lx instead of the colour scheme's selection 0x%06lx\n",
                   Theme, Fill, Colors.Accent);
                ok(InkDistance(Ink, Colors.AccentText) <= 48,
                   "Under %ls the selected navigation label is drawn in 0x%06lx instead of the selection text 0x%06lx\n",
                   Theme, Ink, Colors.AccentText);
            }
            else
            {
                typedef HRESULT(WINAPI * PFN_FLUSH)(VOID);
                PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
                /* What lies behind the glass differs from row to row, so compare the two lines at the pill's lower edge */
                POINT Pill = { Box.left + DIP(30), Box.bottom - DIP(2) - 1 }, Side = { Box.left + DIP(30), Box.bottom - DIP(2) };
                COLORREF Under, Beside, Want;
                HDC Screen;

                ok(Fill != Colors.Accent,
                   "Under %ls the selected navigation item is filled with the selection colour 0x%06lx instead of the "
                   "design's pill\n", Theme, Fill);
                if (pFlush)
                    pFlush();
                ClientToScreen(Tree, &Pill);
                ClientToScreen(Tree, &Side);
                Screen = GetDC(NULL);
                Under = GetPixel(Screen, Pill.x, Pill.y);
                Beside = GetPixel(Screen, Side.x, Side.y);
                ReleaseDC(NULL, Screen);
                Want = Colors.Dark ? RGB(GetRValue(Beside) + (255 - GetRValue(Beside)) * 0x17 / 255,
                                         GetGValue(Beside) + (255 - GetGValue(Beside)) * 0x17 / 255,
                                         GetBValue(Beside) + (255 - GetBValue(Beside)) * 0x17 / 255)
                                   : RGB(GetRValue(Beside) * (255 - 0x0F) / 255, GetGValue(Beside) * (255 - 0x0F) / 255,
                                         GetBValue(Beside) * (255 - 0x0F) / 255);
                ok(labs((LONG)GetRValue(Under) - GetRValue(Want)) <= 3 && labs((LONG)GetGValue(Under) - GetGValue(Want)) <= 3 &&
                       labs((LONG)GetBValue(Under) - GetBValue(Want)) <= 3,
                   "Under %ls the selected navigation item shows 0x%06lx over the sidebar's 0x%06lx instead of the spec's "
                   "--fill-subtle-selected 0x%06lx\n", Theme, Under, Beside, Want);
                if (Colors.SpecSelection)
                {
                    COLORREF Icon = CLR_INVALID, IconBack;
                    POINT Origin = { Box.left, Box.top };
                    LONG Strongest = -1;

                    if (pFlush)
                        pFlush();
                    ClientToScreen(Tree, &Origin);
                    Screen = GetDC(NULL);
                    IconBack = GetPixel(Screen, Origin.x + DIP(4), Origin.y + (Box.bottom - Box.top) / 2);
                    for (X = DIP(6); X < DIP(40); X++)
                    {
                        LONG Line;

                        for (Line = DIP(4); Line < Box.bottom - Box.top - DIP(4); Line++)
                        {
                            COLORREF Pixel = GetPixel(Screen, Origin.x + X, Origin.y + Line);

                            if (Pixel != CLR_INVALID && InkDistance(Pixel, IconBack) > Strongest)
                            {
                                Strongest = InkDistance(Pixel, IconBack);
                                Icon = Pixel;
                            }
                        }
                    }
                    ReleaseDC(NULL, Screen);
                    ok(InkDistance(Icon, Colors.Link) <= 48,
                       "Under %ls the selected navigation icon is drawn in 0x%06lx instead of the spec's --accent-text "
                       "0x%06lx\n", Theme, Icon, Colors.Link);
                }
            }
        }
    }
    if (Settings.Window)
    {
        HWND Search = FindWindowExW(Settings.Window, NULL, L"Edit", NULL), Combo = NULL;
        RECT Box;
        HDC Dc;

        ok(Search != NULL, "Under %ls the search box is missing\n", Theme);
        if (Search && Highlight)
        {
            GetClientRect(Search, &Box);
            RedrawWindow(Search, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
            Dc = GetDC(Search);
            ok(GetPixel(Dc, Box.right - 2, Box.bottom / 2) == Colors.Card,
               "Under %ls the search box fills 0x%06lx instead of the line edit's view background 0x%06lx\n", Theme,
               GetPixel(Dc, Box.right - 2, Box.bottom / 2), Colors.Card);
            ReleaseDC(Search, Dc);
        }
        EnumChildWindows(Settings.Window, FindVisibleCombo, (LPARAM)&Combo);
        ok(Combo != NULL, "Under %ls the Display page shows no drop-down list\n", Theme);
        if (Combo && Highlight)
        {
            GetClientRect(Combo, &Box);
            RedrawWindow(Combo, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
            Dc = GetDC(Combo);
            ok(Exact ? GetPixel(Dc, DIP(6), Box.bottom / 2) == Colors.ControlFill
                     : InkDistance(GetPixel(Dc, DIP(6), Box.bottom / 2), Colors.ControlFill) <= 3 * 8,
               "Under %ls the drop-down list face is 0x%06lx instead of the button face 0x%06lx\n", Theme,
               GetPixel(Dc, DIP(6), Box.bottom / 2), Colors.ControlFill);
            ReleaseDC(Combo, Dc);
        }
    }
    CloseSettings(&Settings);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0);
    if (Had)
        ok(pApply(Global) == S_OK, "The global theme '%ls' could not be applied again\n", Global);
    else
        pClear();
}

START_TEST(SettingsNavSelection)
{
    CheckNavSelection(L"org.kde.breeze.desktop", TRUE, TRUE);
    CheckNavSelection(L"org.kde.oxygen", TRUE, FALSE);
    CheckNavSelection(L"org.libernt.earzu", FALSE, FALSE);
    CheckNavSelection(L"org.libernt.earzudark", FALSE, FALSE);
}

typedef ULONG (WINAPI *PFN_GET_ADAPTERS_ADDRESSES)(ULONG, ULONG, PVOID, PIP_ADAPTER_ADDRESSES, PULONG);

typedef struct _ADAPTER_ROW
{
    PCWSTR Name;
    WCHAR Address[16];
    WCHAR Gateway[16];
    HWND Row;
} ADAPTER_ROW;

static BOOL
Ipv4Text(const SOCKET_ADDRESS *Address, PWSTR Text)
{
    const BYTE *Bytes;

    if (!Address->lpSockaddr || Address->lpSockaddr->sa_family != AF_INET)
        return FALSE;
    Bytes = (const BYTE *)&((const SOCKADDR_IN *)Address->lpSockaddr)->sin_addr;
    wsprintfW(Text, L"%u.%u.%u.%u", Bytes[0], Bytes[1], Bytes[2], Bytes[3]);
    return TRUE;
}

static BOOL CALLBACK
FindAdapterRow(HWND Window, LPARAM Param)
{
    ADAPTER_ROW *Adapter = (ADAPTER_ROW *)Param;
    WCHAR Class[32], Text[512];

    if (GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpiW(Class, L"Button") &&
        GetWindowTextW(Window, Text, _countof(Text)) && !StrCmpNW(Text, Adapter->Name, lstrlenW(Adapter->Name)) &&
        StrStrW(Text, Adapter->Address) && StrStrW(Text, Adapter->Gateway))
    {
        Adapter->Row = Window;
        return FALSE;
    }
    return TRUE;
}

START_TEST(SettingsNetwork)
{
    const ULONG Flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST;
    HMODULE IpHelper = LoadLibraryW(L"iphlpapi.dll");
    PFN_GET_ADAPTERS_ADDRESSES pGetAdaptersAddresses =
        IpHelper ? (PFN_GET_ADAPTERS_ADDRESSES)GetProcAddress(IpHelper, "GetAdaptersAddresses") : NULL;
    ULONG Size = 0, Result;
    PIP_ADAPTER_ADDRESSES Table = NULL, Entry;
    ADAPTER_ROW Adapter = { NULL };
    SETTINGS Settings;

    ok(pGetAdaptersAddresses != NULL, "GetAdaptersAddresses is missing\n");
    if (!pGetAdaptersAddresses)
        return;
    Result = pGetAdaptersAddresses(AF_UNSPEC, Flags, NULL, NULL, &Size);
    ok(Result == ERROR_BUFFER_OVERFLOW, "GetAdaptersAddresses returned %lu for its size\n", Result);
    if (Result == ERROR_BUFFER_OVERFLOW)
        Table = (PIP_ADAPTER_ADDRESSES)HeapAlloc(GetProcessHeap(), 0, Size);
    Result = Table ? pGetAdaptersAddresses(AF_UNSPEC, Flags, NULL, Table, &Size) : ERROR_NOT_ENOUGH_MEMORY;
    ok(Result == ERROR_SUCCESS, "GetAdaptersAddresses returned %lu\n", Result);
    for (Entry = Result == ERROR_SUCCESS ? Table : NULL; Entry && !Adapter.Name; Entry = Entry->Next)
    {
        PIP_ADAPTER_UNICAST_ADDRESS Unicast;
        PIP_ADAPTER_GATEWAY_ADDRESS Gateway;

        if (Entry->IfType == IF_TYPE_SOFTWARE_LOOPBACK || Entry->IfType == IF_TYPE_TUNNEL ||
            Entry->OperStatus != IfOperStatusUp || !Entry->FriendlyName || !Entry->FriendlyName[0])
            continue;
        for (Unicast = Entry->FirstUnicastAddress; Unicast; Unicast = Unicast->Next)
        {
            if (Ipv4Text(&Unicast->Address, Adapter.Address))
                break;
        }
        for (Gateway = Entry->FirstGatewayAddress; Gateway; Gateway = Gateway->Next)
        {
            if (Ipv4Text(&Gateway->Address, Adapter.Gateway))
                break;
        }
        if (Unicast && Gateway)
            Adapter.Name = Entry->FriendlyName;
    }
    if (!Adapter.Name)
    {
        skip("No connected adapter has an IPv4 address and an IPv4 gateway\n");
        HeapFree(GetProcessHeap(), 0, Table);
        FreeLibrary(IpHelper);
        return;
    }
    if (OpenSettings(L"ms-settings:network", &Settings) && Settings.Window)
    {
        EnumChildWindows(Settings.Window, FindAdapterRow, (LPARAM)&Adapter);
        ok(Adapter.Row != NULL, "The Network page has no row for %ls with %ls through gateway %ls\n", Adapter.Name,
           Adapter.Address, Adapter.Gateway);
    }
    CloseSettings(&Settings);
    HeapFree(GetProcessHeap(), 0, Table);
    FreeLibrary(IpHelper);
}
