/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Picking a theme in the Personalization drop-down with real mouse and keyboard input applies it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <psapi.h>
#include <libernt/lnttheme.h>
#include "backdrop.h"

typedef HRESULT(WINAPI *PFN_CLEAR)(VOID);
typedef HRESULT(WINAPI *PFN_APPLY)(PCWSTR);

static VOID
SettingsPath(PWSTR Path)
{
    GetWindowsDirectoryW(Path, MAX_PATH);
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
}

typedef struct _COMBO_FIND
{
    HWND Parent;
    HWND Top;
    LONG TopY;
} COMBO_FIND;

static BOOL CALLBACK
FindTopCombo(HWND Window, LPARAM Param)
{
    COMBO_FIND *Find = (COMBO_FIND *)Param;
    WCHAR Class[32];
    RECT Box;

    if (GetParent(Window) != Find->Parent || !IsWindowVisible(Window) || !GetClassNameW(Window, Class, _countof(Class)) ||
        lstrcmpiW(Class, L"ComboBox"))
        return TRUE;
    GetWindowRect(Window, &Box);
    if (!Find->Top || Box.top < Find->TopY)
    {
        Find->Top = Window;
        Find->TopY = Box.top;
    }
    return TRUE;
}

static HWND MenuShownWindow;

static VOID CALLBACK
MenuShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[64];

    if (Object == OBJID_WINDOW && Window && GetClassNameW(Window, Class, _countof(Class)) &&
        !lstrcmpW(Class, L"LiberNTSettingsMenu"))
    {
        MenuShownWindow = Window;
        PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
    }
}

static LONG ChildrenCreated;

static VOID CALLBACK
WindowCreated(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (Object == OBJID_WINDOW && Child == CHILDID_SELF)
        ChildrenCreated++;
}

static BOOL CALLBACK
CountChild(HWND Window, LPARAM Param)
{
    (*(LONG *)Param)++;
    return TRUE;
}

static VOID
ClickAt(LONG X, LONG Y)
{
    INPUT Input[3];
    LONG Cx = GetSystemMetrics(SM_CXSCREEN) - 1, Cy = GetSystemMetrics(SM_CYSCREEN) - 1;

    ZeroMemory(Input, sizeof(Input));
    for (UINT i = 0; i < _countof(Input); i++)
    {
        Input[i].type = INPUT_MOUSE;
        Input[i].mi.dx = MulDiv(X, 65535, Cx);
        Input[i].mi.dy = MulDiv(Y, 65535, Cy);
        Input[i].mi.dwFlags = MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_MOVE;
    }
    Input[1].mi.dwFlags |= MOUSEEVENTF_LEFTDOWN;
    Input[2].mi.dwFlags |= MOUSEEVENTF_LEFTUP;
    SendInput(_countof(Input), Input, sizeof(INPUT));
}

static VOID
PressKeys(const WORD *Keys, UINT Count)
{
    INPUT Input[16];
    UINT Used = 0;

    ZeroMemory(Input, sizeof(Input));
    for (UINT i = 0; i < Count && Used + 2 <= _countof(Input); i++)
    {
        Input[Used].type = INPUT_KEYBOARD;
        Input[Used++].ki.wVk = Keys[i];
        Input[Used].type = INPUT_KEYBOARD;
        Input[Used].ki.wVk = Keys[i];
        Input[Used++].ki.dwFlags = KEYEVENTF_KEYUP;
    }
    SendInput(Used, Input, sizeof(INPUT));
}

static HWND
OpenThemeMenu(HWND Window, HWND *Combo)
{
    COMBO_FIND Find = { Window, NULL, 0 };
    RECT Box;
    MSG Message;

    EnumChildWindows(Window, FindTopCombo, (LPARAM)&Find);
    *Combo = Find.Top;
    if (!Find.Top)
        return NULL;
    GetWindowRect(Find.Top, &Box);
    MenuShownWindow = NULL;
    ClickAt((Box.left + Box.right) / 2, (Box.top + Box.bottom) / 2);
    while (!MenuShownWindow && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    return MenuShownWindow;
}

static ULONG *
CaptureScreen(const RECT *Area)
{
    const LONG Width = Area->right - Area->left, Height = Area->bottom - Area->top;
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB } };
    ULONG *Pixels = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)Width * Height * sizeof(ULONG));
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, Width, Height);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    BOOL Copied;

    WaitForFrames();
    Copied = BitBlt(Memory, 0, 0, Width, Height, Screen, Area->left, Area->top, SRCCOPY);
    SelectObject(Memory, Old);
    Copied = Copied && Pixels && GetDIBits(Memory, Bitmap, 0, Height, Pixels, &Info, DIB_RGB_COLORS) == Height;
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    ok(Copied, "The screen could not be read\n");
    if (Copied)
        return Pixels;
    if (Pixels)
        HeapFree(GetProcessHeap(), 0, Pixels);
    return NULL;
}

static VOID
CheckMenuShadow(HWND Menu, LONG Margin, const RECT *Area, const ULONG *Closed, LONG X, LONG Y)
{
    const LONG Width = Area->right - Area->left;
    ULONG *Opened = CaptureScreen(Area), *Moved = NULL;
    UINT Darker = 0, Outside = 0, Inside = 0;
    POINT Point = { X, Y };
    RECT Body;

    GetWindowRect(Menu, &Body);
    InflateRect(&Body, -Margin, -Margin);
    SetCursorPos(X, Y);
    ScreenToClient(Menu, &Point);
    SendMessageW(Menu, WM_MOUSEMOVE, 0, MAKELPARAM(Point.x, Point.y));
    if (Opened)
        Moved = CaptureScreen(Area);
    for (LONG i = 0; Moved && i < Width * (Area->bottom - Area->top); i++)
    {
        const POINT At = { Area->left + i % Width, Area->top + i / Width };
        const ULONG Change = (Opened[i] ^ Moved[i]) & 0xFFFFFF;

        if (PtInRect(&Body, At))
        {
            if (Change && At.x < (Body.left + X) / 2)
                Inside++;
            continue;
        }
        if (Change)
            Outside++;
        if (Closed && GetGValue(Opened[i]) < GetGValue(Closed[i]))
            Darker++;
    }
    if (Moved)
    {
        ok(Darker != 0, "The open list has no shadow\n");
        ok(Inside != 0, "Pointing at an item did not highlight it\n");
        ok(Outside == 0, "Pointing at an item changed %u pixels around the list\n", Outside);
        HeapFree(GetProcessHeap(), 0, Moved);
    }
    if (Opened)
        HeapFree(GetProcessHeap(), 0, Opened);
}

/* Moves the pointer to an item. The message makes sure that the list has drawn it on return */
static VOID
PointAt(HWND Menu, const RECT *Body, UINT Dpi, LONG Item)
{
    POINT Point = { (Body->left + Body->right) / 2,
                    Body->top + MulDiv(4, Dpi, 96) + Item * MulDiv(32, Dpi, 96) + MulDiv(16, Dpi, 96) };

    SetCursorPos(Point.x, Point.y);
    ScreenToClient(Menu, &Point);
    SendMessageW(Menu, WM_MOUSEMOVE, 0, MAKELPARAM(Point.x, Point.y));
}

static UINT
Differences(const ULONG *First, const ULONG *Second, const RECT *Body, LONG From, LONG To)
{
    const LONG Width = Body->right - Body->left;
    UINT Count = 0;

    for (LONG i = From * Width; First && Second && i < To * Width; i++)
        Count += ((First[i] ^ Second[i]) & 0xFFFFFF) != 0;
    return Count;
}

static VOID
CheckLastThemes(HWND Combo, LONG Count)
{
    static const PCWSTR Last[] = { L"Earzu", L"Earzu Dark", L"Sab", L"Sab Dark", L"Earzu Dark 2" };

    for (LONG i = 0; i < (LONG)_countof(Last) && Count >= (LONG)_countof(Last); i++)
    {
        const LONG Item = Count - _countof(Last) + i;
        WCHAR Name[128] = L"";

        if (SendMessageW(Combo, CB_GETLBTEXTLEN, Item, 0) < (LONG)_countof(Name))
            SendMessageW(Combo, CB_GETLBTEXT, Item, (LPARAM)Name);
        ok(!lstrcmpW(Name, Last[i]), "Theme %ld of %ld is '%ls' instead of '%ls'\n", Item + 1, Count, Name, Last[i]);
    }
}

static VOID
CheckMenuHover(HWND Window, HANDLE Process)
{
    PROCESS_MEMORY_COUNTERS Start = { sizeof(Start) }, End = { sizeof(End) };
    ULONG *First, *Other, *Again, *Checked, *Opened;
    LONG Margin, Row, Pad, Height;
    HWND Menu, Combo;
    ULONG Picture;
    RECT Body;
    UINT Dpi = GetDpiForWindow(Window);

    Menu = OpenThemeMenu(Window, &Combo);
    ok(Menu != NULL, "The Theme drop-down did not open its list\n");
    if (!Menu)
        return;
    Margin = MulDiv(96, Dpi, 96);
    Row = MulDiv(32, Dpi, 96);
    Pad = MulDiv(4, Dpi, 96);
    GetWindowRect(Menu, &Body);
    Picture = (Body.right - Body.left) * (Body.bottom - Body.top) * sizeof(ULONG) / 4096;
    InflateRect(&Body, -Margin, -Margin);
    Height = Body.bottom - Body.top;

    PointAt(Menu, &Body, Dpi, 1);
    First = CaptureScreen(&Body);
    PointAt(Menu, &Body, Dpi, 2);
    Other = CaptureScreen(&Body);
    ok(Differences(First, Other, &Body, Pad + Row, Pad + 2 * Row) != 0, "The old item kept its highlight\n");
    ok(Differences(First, Other, &Body, Pad + 2 * Row, Pad + 3 * Row) != 0, "The new item has no highlight\n");
    ok(Differences(First, Other, &Body, 0, Pad + Row) == 0 &&
       Differences(First, Other, &Body, Pad + 3 * Row, Height) == 0, "Items that the pointer did not touch changed\n");

    ok(GetProcessMemoryInfo(Process, &Start, sizeof(Start)), "GetProcessMemoryInfo failed: %lu\n", GetLastError());
    for (LONG i = 0; i < 8; i++)
        PointAt(Menu, &Body, Dpi, 1 + (i & 1));
    PointAt(Menu, &Body, Dpi, 1);
    ok(GetProcessMemoryInfo(Process, &End, sizeof(End)), "GetProcessMemoryInfo failed: %lu\n", GetLastError());
    ok(End.PageFaultCount - Start.PageFaultCount < Picture,
       "Nine steps over the items touched %lu new pages, the picture of the whole list has %lu\n",
       End.PageFaultCount - Start.PageFaultCount, Picture);
    Again = CaptureScreen(&Body);
    ok(Differences(First, Again, &Body, 0, Height) == 0, "The same item looks different after the pointer came back\n");

    PointAt(Menu, &Body, Dpi, 0);
    Checked = CaptureScreen(&Body);
    SendMessageW(Combo, WM_KEYDOWN, VK_ESCAPE, 0);
    SendMessageW(Combo, CB_SHOWDROPDOWN, TRUE, 0);
    Menu = FindWindowW(L"LiberNTSettingsMenu", NULL);
    ok(Menu != NULL, "The list did not open from the keyboard\n");
    Opened = CaptureScreen(&Body);
    ok(Differences(Checked, Opened, &Body, 0, Height) == 0,
       "An item that gets its highlight later looks different in %u pixels\n", Differences(Checked, Opened, &Body, 0, Height));
    SendMessageW(Combo, WM_KEYDOWN, VK_ESCAPE, 0);
    ok(!FindWindowW(L"LiberNTSettingsMenu", NULL), "Escape did not close the list\n");

    ULONG *Captures[] = { First, Other, Again, Checked, Opened };
    for (UINT i = 0; i < _countof(Captures); i++)
    {
        if (Captures[i])
            HeapFree(GetProcessHeap(), 0, Captures[i]);
    }
}

static VOID
WaitGlobalTheme(HKEY Key, HANDLE Changed, BOOL WantEmpty, PCWSTR Before)
{
    for (;;)
    {
        WCHAR Value[MAX_PATH];
        DWORD Size = sizeof(Value);

        ResetEvent(Changed);
        RegNotifyChangeKeyValue(Key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, Changed, TRUE);
        if (RegGetValueW(Key, NULL, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Value, &Size) != ERROR_SUCCESS)
            Value[0] = 0;
        if (WantEmpty ? !Value[0] : (Value[0] && lstrcmpiW(Value, Before)))
            return;
        WaitForSingleObject(Changed, INFINITE);
    }
}

static VOID
TestPickByInput(VOID)
{
    static const WORD PickFirst[] = { VK_HOME, VK_RETURN };
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2], Before[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    HWINEVENTHOOK Hook = NULL, CreateHook = NULL;
    HANDLE Changed = CreateEventW(NULL, TRUE, FALSE, NULL);
    HKEY Key = NULL;
    HWND Window, Combo, Menu;
    RECT Box, Client;
    UINT Dpi;
    LONG Count, Target, Margin, X, Y, Children = 0;
    ULONG *Closed = NULL;
    DWORD Size;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_NOTIFY | KEY_QUERY_VALUE, NULL, &Key, NULL) !=
        ERROR_SUCCESS)
    {
        ok(0, "The theme key could not be opened\n");
        CloseHandle(Changed);
        return;
    }
    SettingsPath(Path);
    wsprintfW(Command, L"\"%s\" ms-settings:personalization", Path);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        ok(0, "systemsettings.exe did not start: %lu\n", GetLastError());
        RegCloseKey(Key);
        CloseHandle(Changed);
        return;
    }
    WaitForInputIdle(Info.hProcess, INFINITE);
    Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    ok(Window != NULL, "The Settings window is missing\n");
    if (!Window)
        goto Done;
    Dpi = GetDpiForWindow(Window);
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, MenuShown, Info.dwProcessId, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "The menu could not be watched\n");
    CreateHook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_CREATE, NULL, WindowCreated, Info.dwProcessId, 0,
                                 WINEVENT_OUTOFCONTEXT);
    ok(CreateHook != NULL, "New windows could not be watched\n");
    if (!Hook || !CreateHook)
        goto Done;

    GetClientRect(Window, &Client);
    MapWindowPoints(Window, NULL, (POINT *)&Client, 2);
    Client.left += MulDiv(300, Dpi, 96);
    SetRect(&Box, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    IntersectRect(&Client, &Client, &Box);
    Closed = CaptureScreen(&Client);
    CheckMenuHover(Window, Info.hProcess);
    Menu = OpenThemeMenu(Window, &Combo);
    ok(Combo != NULL, "The Theme drop-down is missing\n");
    ok(Menu != NULL, "Clicking the Theme drop-down did not open its list\n");
    if (!Combo || !Menu)
        goto Done;
    Count = (LONG)SendMessageW(Combo, CB_GETCOUNT, 0, 0);
    ok(Count > 2 && SendMessageW(Combo, CB_GETCURSEL, 0, 0) == 0,
       "The Theme drop-down lists %ld themes with %ld picked instead of LiberNT first\n", Count,
       (LONG)SendMessageW(Combo, CB_GETCURSEL, 0, 0));
    if (Count <= 2)
        goto Done;
    CheckLastThemes(Combo, Count);
    Target = 2;
    Margin = MulDiv(96, Dpi, 96);
    GetWindowRect(Menu, &Box);
    X = (Box.left + Box.right) / 2;
    Y = Box.top + Margin + MulDiv(4, Dpi, 96) + Target * MulDiv(32, Dpi, 96) + MulDiv(16, Dpi, 96);
    Size = sizeof(Before);
    if (RegGetValueW(Key, NULL, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Before, &Size) != ERROR_SUCCESS)
        Before[0] = 0;
    CheckMenuShadow(Menu, Margin, &Client, Closed, X, Y);
    EnumChildWindows(Window, CountChild, (LPARAM)&Children);
    ChildrenCreated = 0;
    ClickAt(X, Y);
    WaitGlobalTheme(Key, Changed, FALSE, Before);
    ok(!FindWindowW(L"LiberNTSettingsMenu", NULL) || !IsWindowVisible(FindWindowW(L"LiberNTSettingsMenu", NULL)),
       "The list stayed open after a theme was clicked\n");
    ok(SendMessageW(Combo, CB_GETCURSEL, 0, 0) == Target || !IsWindow(Combo),
       "The drop-down shows item %ld after item %ld was clicked\n", (LONG)SendMessageW(Combo, CB_GETCURSEL, 0, 0), Target);

    Menu = OpenThemeMenu(Window, &Combo);
    ok(Menu != NULL, "Clicking the Theme drop-down a second time did not open its list\n");
    if (!Menu)
        goto Done;
    /* The list opens after the theme is applied, and the events arrive in order */
    ok(ChildrenCreated > 0 && ChildrenCreated < 2 * Children,
       "Picking a theme created %ld windows on a page of %ld: the page was built more than once\n", ChildrenCreated, Children);
    PressKeys(PickFirst, _countof(PickFirst));
    WaitGlobalTheme(Key, Changed, TRUE, NULL);
    ok(SendMessageW(Combo, CB_GETCURSEL, 0, 0) == 0 || !IsWindow(Combo),
       "The keyboard pick left item %ld shown instead of LiberNT\n", (LONG)SendMessageW(Combo, CB_GETCURSEL, 0, 0));

Done:
    if (Closed)
        HeapFree(GetProcessHeap(), 0, Closed);
    if (Hook)
        UnhookWinEvent(Hook);
    if (CreateHook)
        UnhookWinEvent(CreateHook);
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    RegCloseKey(Key);
    CloseHandle(Changed);
}

START_TEST(ThemePick)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    WCHAR Saved[MAX_PATH];
    DWORD Size = sizeof(Saved);
    BOOL Animation = FALSE;

    ok(Engine != NULL, "lnttheme.dll is missing\n");
    if (!pClear || !pApply)
        return;
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Saved, &Size) !=
        ERROR_SUCCESS)
        Saved[0] = 0;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &Animation, 0);
    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, NULL, 0);
    pClear();
    TestPickByInput();
    pClear();
    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)(ULONG_PTR)Animation, 0);
    if (Saved[0])
        pApply(Saved);
}
