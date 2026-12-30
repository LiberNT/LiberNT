/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Settings switches and drop-downs follow the LiberNT design in every state
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <math.h>
#include "builtintheme.h"

#define PERSONALIZE_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"

typedef struct _SETTINGS
{
    PROCESS_INFORMATION Info;
    HWND Window;
    UINT Dpi;
    LONG Right;
} SETTINGS;

typedef struct _FOUND
{
    HWND Parent;
    PCWSTR Class;
    BOOL Checkbox;
    HWND Item[16];
    UINT Count;
} FOUND;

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
OpenSettings(PCWSTR Uri, SETTINGS *Settings)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    RECT Client;
    LONG Space, Width;
    UINT Dpi;

    ZeroMemory(Settings, sizeof(*Settings));
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" %s", Path, Uri);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Settings->Info))
    {
        ok(0, "systemsettings.exe did not start: %lu\n", GetLastError());
        return FALSE;
    }
    WaitForInputIdle(Settings->Info.hProcess, INFINITE);
    Settings->Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    ok(Settings->Window != NULL, "The Settings window for %ls is missing\n", Uri);
    if (!Settings->Window)
        return FALSE;
    Dpi = Settings->Dpi = GetDpiForWindow(Settings->Window);
    GetClientRect(Settings->Window, &Client);
    Space = max(0, Client.right - MulDiv(248, Dpi, 96) - 2 * MulDiv(44, Dpi, 96) - ContentGutter(Settings->Window));
    Width = min(Space, MulDiv(800, Dpi, 96));
    Settings->Right = MulDiv(248, Dpi, 96) + MulDiv(44, Dpi, 96) + (Space - Width) / 2 + Width;
    return TRUE;
}

static VOID
CloseSettings(SETTINGS *Settings)
{
    if (!Settings->Info.hProcess)
        return;
    if (Settings->Window)
        PostMessageW(Settings->Window, WM_CLOSE, 0, 0);
    WaitForSingleObject(Settings->Info.hProcess, INFINITE);
    CloseHandle(Settings->Info.hThread);
    CloseHandle(Settings->Info.hProcess);
}

static BOOL CALLBACK
FindControls(HWND Window, LPARAM Param)
{
    FOUND *Found = (FOUND *)Param;
    WCHAR Class[32];

    if (GetParent(Window) != Found->Parent || !GetClassNameW(Window, Class, _countof(Class)) ||
        lstrcmpiW(Class, Found->Class) || Found->Count >= _countof(Found->Item))
        return TRUE;
    if (Found->Checkbox && (GetWindowLongW(Window, GWL_STYLE) & BS_TYPEMASK) != BS_CHECKBOX)
        return TRUE;
    Found->Item[Found->Count++] = Window;
    return TRUE;
}

static RECT
ClientBox(HWND Parent, HWND Child)
{
    RECT Box;

    GetWindowRect(Child, &Box);
    MapWindowPoints(NULL, Parent, (POINT *)&Box, 2);
    return Box;
}

static COLORREF
Pixel(HWND Window, LONG X, LONG Y)
{
    HDC Dc = GetDC(Window);
    COLORREF Color = GetPixel(Dc, X, Y);

    ReleaseDC(Window, Dc);
    return Color;
}

static COLORREF
Over(COLORREF Base, COLORREF Ink, int Alpha)
{
    return RGB(GetRValue(Base) + (GetRValue(Ink) - GetRValue(Base)) * Alpha / 255,
               GetGValue(Base) + (GetGValue(Ink) - GetGValue(Base)) * Alpha / 255,
               GetBValue(Base) + (GetBValue(Ink) - GetBValue(Base)) * Alpha / 255);
}

static BOOL
Near(COLORREF A, COLORREF B, int Tolerance)
{
    return abs(GetRValue(A) - GetRValue(B)) <= Tolerance && abs(GetGValue(A) - GetGValue(B)) <= Tolerance &&
           abs(GetBValue(A) - GetBValue(B)) <= Tolerance;
}

static int
Distance(COLORREF A, COLORREF B)
{
    return abs(GetRValue(A) - GetRValue(B)) + abs(GetGValue(A) - GetGValue(B)) + abs(GetBValue(A) - GetBValue(B));
}

static VOID
Repaint(HWND Window)
{
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
}

static VOID
Hover(HWND Parent, HWND Control)
{
    RECT Box;
    POINT Center;

    SetWindowPos(Parent, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    GetWindowRect(Control, &Box);
    Center.x = (Box.left + Box.right) / 2;
    Center.y = (Box.top + Box.bottom) / 2;
    SetCursorPos(Center.x, Center.y);
    ok(WindowFromPoint(Center) == Control, "The pointer at %ld,%ld is over %p, not the control %p\n", Center.x, Center.y,
       WindowFromPoint(Center), Control);
    SendMessageW(Control, WM_MOUSEMOVE, 0, MAKELPARAM((Box.right - Box.left) / 2, (Box.bottom - Box.top) / 2));
    Repaint(Control);
}

static VOID
Leave(HWND Control)
{
    SetCursorPos(0, 0);
    SendMessageW(Control, WM_MOUSELEAVE, 0, 0);
    SetWindowPos(GetParent(Control), HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    Repaint(Control);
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
TestSwitches(VOID)
{
    SETTINGS Settings;
    FOUND Found = { 0 };
    UINT Dpi;

    if (!OpenSettings(L"ms-settings:taskbar", &Settings))
        goto Done;
    Dpi = Settings.Dpi;
    Found.Parent = Settings.Window;
    Found.Class = L"Button";
    Found.Checkbox = TRUE;
    EnumChildWindows(Settings.Window, FindControls, (LPARAM)&Found);
    ok(Found.Count >= 2, "The Taskbar page shows %u switches\n", Found.Count);
    for (UINT i = 0; i < Found.Count && i < 2; i++)
    {
        HWND Switch = Found.Item[i];
        RECT Box = (ShowControl(Settings.Window, Switch), ClientBox(Settings.Window, Switch));
        BOOL On = SendMessageW(Switch, BM_GETCHECK, 0, 0) == BST_CHECKED;
        COLORREF Card = Pixel(Settings.Window, Box.left - 4, (Box.top + Box.bottom) / 2), Track, Knob;
        WCHAR Name[128] = L"";

        ok(Box.right - Box.left == 44 && Box.bottom - Box.top == 26, "Switch %u is %ldx%ld instead of 44x26\n", i,
           Box.right - Box.left, Box.bottom - Box.top);
        ok(Box.right == Settings.Right - 16, "Switch %u ends at %ld instead of 16 inside the row at %ld\n", i, Box.right,
           Settings.Right - 16);
        ok(GetWindowTextW(Switch, Name, _countof(Name)) > 0, "Switch %u has no accessible name\n", i);
        if (Dpi != 96 || Box.right - Box.left != 44 || Box.bottom - Box.top != 26)
            continue;
        Leave(Switch);
        if (On)
        {
            Track = Pixel(Switch, 10, 13);
            Knob = Pixel(Switch, 31, 13);
            ok(max(GetRValue(Track), max(GetGValue(Track), GetBValue(Track))) -
                       min(GetRValue(Track), min(GetGValue(Track), GetBValue(Track))) > 60,
               "The on switch track 0x%06lx is not the accent\n", Track);
            ok(Near(Pixel(Switch, 23, 13), Knob, 3) && !Near(Pixel(Switch, 18, 13), Knob, 3),
               "The on knob does not span 21 to 41\n");
            ok(Distance(Pixel(Switch, 20, 13), Track) < Distance(Pixel(Switch, 20, 13), Knob),
               "The on knob reaches x 20 without the pointer over it\n");
            Hover(Settings.Window, Switch);
            Track = Pixel(Switch, 10, 13);
            ok(Distance(Pixel(Switch, 20, 13), Knob) < Distance(Pixel(Switch, 20, 13), Track),
               "The hovered on knob does not grow to start at 20\n");
            Leave(Switch);
        }
        else
        {
            Track = Over(Card, RGB(0, 0, 0), 0x06);
            Knob = Over(Track, RGB(0, 0, 0), 0x9E);
            ok(Near(Pixel(Switch, 32, 13), Track, 2), "The off switch track reads 0x%06lx instead of 0x%06lx\n",
               Pixel(Switch, 32, 13), Track);
            ok(Near(Pixel(Switch, 13, 13), Knob, 3), "The off knob reads 0x%06lx instead of 0x%06lx\n",
               Pixel(Switch, 13, 13), Knob);
            ok(Near(Pixel(Switch, 22, 0), Over(Track, RGB(0, 0, 0), 0x73), 3),
               "The off switch ring reads 0x%06lx instead of 0x%06lx\n", Pixel(Switch, 22, 0),
               Over(Track, RGB(0, 0, 0), 0x73));
            ok(Near(Pixel(Switch, 5, 13), Track, 3), "The knob reaches x 5 without the pointer over it\n");
            Hover(Settings.Window, Switch);
            ok(Near(Pixel(Switch, 32, 13), Over(Card, RGB(0, 0, 0), 0x0B), 2),
               "The hovered off track reads 0x%06lx instead of 0x%06lx\n", Pixel(Switch, 32, 13),
               Over(Card, RGB(0, 0, 0), 0x0B));
            ok(!Near(Pixel(Switch, 5, 13), Over(Card, RGB(0, 0, 0), 0x0B), 3), "The hovered knob does not grow to 5\n");
            SendMessageW(Switch, BM_SETSTATE, TRUE, 0);
            ok(!Near(Pixel(Switch, 24, 13), Over(Card, RGB(0, 0, 0), 0x0B), 3), "The pressed knob does not stretch to 26\n");
            SendMessageW(Switch, BM_SETSTATE, FALSE, 0);
            Leave(Switch);
            EnableWindow(Switch, FALSE);
            Repaint(Switch);
            ok(Near(Pixel(Switch, 32, 13), Over(Track, Card, 153), 2),
               "The disabled track reads 0x%06lx instead of 40%% of 0x%06lx\n", Pixel(Switch, 32, 13), Track);
            EnableWindow(Switch, TRUE);
            Repaint(Switch);
        }
    }
Done:
    CloseSettings(&Settings);
}

static BOOL
Inked(HWND Window, LONG From, LONG To, LONG Top, LONG Bottom, COLORREF Back)
{
    HDC Dc = GetDC(Window);
    BOOL Ink = FALSE;

    for (LONG X = From; X < To && !Ink; X++)
    {
        for (LONG Y = Top; Y < Bottom && !Ink; Y++)
            Ink = !Near(GetPixel(Dc, X, Y), Back, 8);
    }
    ReleaseDC(Window, Dc);
    return Ink;
}

static VOID
TestSelect(VOID)
{
    SETTINGS Settings;
    FOUND Found = { 0 };
    HWND Select;
    RECT Box;
    COLORREF Card, Face;
    LONG Width, Height;

    if (!OpenSettings(L"ms-settings:display", &Settings))
        goto Done;
    Found.Parent = Settings.Window;
    Found.Class = L"ComboBox";
    EnumChildWindows(Settings.Window, FindControls, (LPARAM)&Found);
    ok(Found.Count >= 1, "The Display page shows no drop-down\n");
    if (!Found.Count)
        goto Done;
    Select = Found.Item[0];
    Box = ClientBox(Settings.Window, Select);
    Width = Box.right - Box.left;
    Height = Box.bottom - Box.top;
    ok(Height == MulDiv(32, Settings.Dpi, 96), "The drop-down is %ld pixels tall instead of 32\n", Height);
    ok(Width >= MulDiv(140, Settings.Dpi, 96), "The drop-down is %ld pixels wide, under its 140 minimum\n", Width);
    ok(Box.right == Settings.Right - MulDiv(16, Settings.Dpi, 96), "The drop-down ends at %ld instead of 16 inside %ld\n",
       Box.right, Settings.Right);
    if (Settings.Dpi != 96 || Height != 32)
        goto Done;
    Leave(Select);
    Card = Pixel(Settings.Window, Box.left - 4, (Box.top + Box.bottom) / 2);
    Face = Over(Card, RGB(255, 255, 255), 0xB8);
    ok(Near(Pixel(Select, 0, 0), Card, 2), "The drop-down corner is not rounded\n");
    ok(Near(Pixel(Select, Width - 30, 4), Face, 2), "The drop-down face reads 0x%06lx instead of 0x%06lx\n",
       Pixel(Select, Width - 30, 4), Face);
    ok(Near(Pixel(Select, Width / 2, 0), Over(Card, RGB(0, 0, 0), 0x12), 2) &&
           Near(Pixel(Select, Width / 2, Height - 1), Over(Card, RGB(0, 0, 0), 0x2B), 2),
       "The drop-down border reads 0x%06lx at the top and 0x%06lx at the bottom instead of 0x%06lx and 0x%06lx\n",
       Pixel(Select, Width / 2, 0), Pixel(Select, Width / 2, Height - 1), Over(Card, RGB(0, 0, 0), 0x12),
       Over(Card, RGB(0, 0, 0), 0x2B));
    ok(!Inked(Select, 2, 13, 4, Height - 4, Face) && Inked(Select, 13, 20, 4, Height - 4, Face),
       "The drop-down text does not start at 13\n");
    ok(Inked(Select, Width - 25, Width - 9, 4, Height - 4, Face) && !Inked(Select, Width - 9, Width - 2, 4, Height - 4, Face),
       "The drop-down chevron does not end 9 pixels from the right\n");
    Hover(Settings.Window, Select);
    ok(Near(Pixel(Select, Width - 30, 4), Over(Card, RGB(0xFA, 0xFA, 0xFC), 0x80), 2),
       "The hovered drop-down face reads 0x%06lx instead of 0x%06lx\n", Pixel(Select, Width - 30, 4),
       Over(Card, RGB(0xFA, 0xFA, 0xFC), 0x80));
    Leave(Select);
    EnableWindow(Select, FALSE);
    Repaint(Select);
    ok(Near(Pixel(Select, Width - 30, 4), Over(Card, RGB(0xFA, 0xFA, 0xFC), 0x4D), 2),
       "The disabled drop-down face reads 0x%06lx instead of 0x%06lx\n", Pixel(Select, Width - 30, 4),
       Over(Card, RGB(0xFA, 0xFA, 0xFC), 0x4D));
    EnableWindow(Select, TRUE);
    Repaint(Select);
Done:
    CloseSettings(&Settings);
}

typedef HRESULT(WINAPI *PFN_DWM_FLUSH)(VOID);

static COLORREF
Mix(COLORREF Base, COLORREF Ink, int Alpha)
{
    return RGB((int)floor(GetRValue(Base) + (GetRValue(Ink) - GetRValue(Base)) * Alpha / 255.0 + 0.5),
               (int)floor(GetGValue(Base) + (GetGValue(Ink) - GetGValue(Base)) * Alpha / 255.0 + 0.5),
               (int)floor(GetBValue(Base) + (GetBValue(Ink) - GetBValue(Base)) * Alpha / 255.0 + 0.5));
}

static COLORREF
Screen(LONG X, LONG Y)
{
    static PFN_DWM_FLUSH pFlush;
    HDC Dc;
    COLORREF Color;

    if (!pFlush)
        pFlush = (PFN_DWM_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    if (pFlush)
    {
        pFlush();
        pFlush();
    }
    Dc = GetDC(NULL);
    Color = GetPixel(Dc, X, Y);
    ReleaseDC(NULL, Dc);
    return Color;
}

static BOOL
ScreenInked(LONG From, LONG To, LONG Top, LONG Bottom, COLORREF Back)
{
    HDC Dc;
    BOOL Ink = FALSE;

    Screen(From, Top);
    Dc = GetDC(NULL);
    for (LONG X = From; X < To && !Ink; X++)
    {
        for (LONG Y = Top; Y < Bottom && !Ink; Y++)
            Ink = !Near(GetPixel(Dc, X, Y), Back, 8);
    }
    ReleaseDC(NULL, Dc);
    return Ink;
}

static HWND
OpenMenu(HWND Select)
{
    SendMessageW(Select, CB_SHOWDROPDOWN, TRUE, 0);
    return FindWindowW(L"LiberNTSettingsMenu", NULL);
}

static VOID
MenuMouse(HWND Menu, UINT Message, LONG X, LONG Y)
{
    RECT Window;

    GetWindowRect(Menu, &Window);
    SetCursorPos(X, Y);
    SendMessageW(Menu, Message, Message == WM_LBUTTONDOWN ? MK_LBUTTON : 0, MAKELPARAM(X - Window.left, Y - Window.top));
}

static VOID
TestMenu(VOID)
{
    SETTINGS Settings;
    FOUND Found = { 0 };
    HWND Select = NULL, Menu;
    RECT Box;
    BOOL Animate = TRUE;
    COLORREF Card, Body, Ring, Hot, Pressed;
    LONG Left, Top, Item, Middle, Other;
    INT Checked, Chosen, Count = 0;
    WCHAR Measure[4] = L"";
    UINT i;

    GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_IMEASURE, Measure, _countof(Measure));
    if (!OpenSettings(L"ms-settings:regionformatting", &Settings))
        goto Done;
    Found.Parent = Settings.Window;
    Found.Class = L"ComboBox";
    EnumChildWindows(Settings.Window, FindControls, (LPARAM)&Found);
    for (i = 0; i < Found.Count && !Select; i++)
    {
        WCHAR First[64] = L"";

        if (SendMessageW(Found.Item[i], CB_GETCOUNT, 0, 0) == 2 &&
            SendMessageW(Found.Item[i], CB_GETLBTEXTLEN, 0, 0) < _countof(First) &&
            SendMessageW(Found.Item[i], CB_GETLBTEXT, 0, (LPARAM)First) > 0 && !lstrcmpW(First, L"Metric"))
            Select = Found.Item[i];
    }
    ok(Select != NULL, "The region page shows no measurement drop-down\n");
    if (!Select || Settings.Dpi != 96)
        goto Done;
    Count = (INT)SendMessageW(Select, CB_GETCOUNT, 0, 0);
    Checked = (INT)SendMessageW(Select, CB_GETCURSEL, 0, 0);
    ok(Checked >= 0 && Checked < Count, "The measurement drop-down shows no current system: %d\n", Checked);
    if (Checked < 0)
        goto Done;
    {
        MONITORINFO Monitor = { sizeof(Monitor) };
        HWND Bar = NULL;
        UINT Step;

        GetMonitorInfoW(MonitorFromWindow(Select, MONITOR_DEFAULTTONEAREST), &Monitor);
        GetWindowRect(Select, &Box);
        for (Step = 0; Step < 20 && Box.bottom + 4 + 4 + Count * 32 + 4 > Monitor.rcWork.bottom - 8; Step++)
        {
            while ((Bar = FindWindowExW(Settings.Window, Bar, L"ScrollBar", NULL)) != NULL)
                SendMessageW(Settings.Window, WM_VSCROLL, SB_LINEDOWN, (LPARAM)Bar);
            GetWindowRect(Select, &Box);
        }
        ok(Box.bottom + 4 + 4 + Count * 32 + 4 <= Monitor.rcWork.bottom - 8,
           "The measurement drop-down could not be scrolled to where its menu opens below it\n");
    }
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &Animate, 0);
    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)FALSE, 0);
    Leave(Select);
    GetWindowRect(Select, &Box);
    Left = Box.left;
    Top = Box.bottom + 4;
    Item = Top + 4;
    Card = Pixel(Settings.Window, ClientBox(Settings.Window, Select).left - 4, ClientBox(Settings.Window, Select).top + 16);
    Checked = (INT)SendMessageW(Select, CB_GETCURSEL, 0, 0);
    Other = (Checked + 1) % Count;
    Menu = OpenMenu(Select);
    ok(Menu != NULL && IsWindowVisible(Menu), "Opening the drop-down shows no menu flyout\n");
    ok(SendMessageW(Select, CB_GETDROPPEDSTATE, 0, 0) == TRUE, "The open drop-down does not report itself dropped\n");
    if (!Menu)
        goto Restore;
    ok(GetWindow(Menu, GW_OWNER) == Settings.Window && (GetWindowLongW(Menu, GWL_EXSTYLE) & WS_EX_LAYERED),
       "The menu flyout is not a layered window owned by Settings\n");
    SendMessageW(Select, CB_SHOWDROPDOWN, FALSE, 0);
    ok(SendMessageW(Select, CB_GETDROPPEDSTATE, 0, 0) == FALSE && SendMessageW(Select, CB_GETCURSEL, 0, 0) == Checked,
       "Closing the menu without a choice changed the drop-down\n");
    Menu = OpenMenu(Select);
    if (!Menu)
        goto Restore;
    Body = Screen(Left + 20, Top + 2);
    Ring = Mix(Body, RGB(255, 255, 255), 0x80);
    Hot = Mix(Body, RGB(0, 0, 0), 0x0B);
    Pressed = Mix(Body, RGB(0, 0, 0), 0x07);
    ok(Body == Card, "The menu body reads 0x%06lx instead of the card 0x%06lx\n", Body, Card);
    Middle = Item + Other * 32 + 16;
    ok(Screen(Left, Middle) == Ring && Screen(Left - 1, Middle) != Ring && Screen(Left + 1, Middle) == Body,
       "The menu's left edge reads 0x%06lx at %ld instead of the 0x%06lx ring at the drop-down's left edge\n",
       Screen(Left, Middle), Left, Ring);
    ok(Screen(Box.right - 1, Middle) == Ring && Screen(Box.right, Middle) != Ring,
       "The menu's right edge reads 0x%06lx at %ld instead of the ring at the drop-down's right edge\n",
       Screen(Box.right - 1, Middle), Box.right - 1);
    ok(Screen(Left + 20, Top) == Mix(Ring, RGB(255, 255, 255), 0xD9) && Screen(Left + 20, Top - 1) != Ring,
       "The menu's top edge reads 0x%06lx at %ld instead of 0x%06lx 4 below the drop-down\n", Screen(Left + 20, Top),
       Top, Mix(Ring, RGB(255, 255, 255), 0xD9));
    ok(Screen(Left + 20, Top + 4 + Count * 32 + 3) == Ring && Screen(Left + 20, Top + 4 + Count * 32 + 4) != Ring,
       "The menu does not end 4 below its %d 32 pixel items\n", Count);
    ok(Screen(Left + 6, Item + Checked * 32 + 16) == Hot,
       "The keyboard-opened menu does not highlight the checked item: 0x%06lx instead of 0x%06lx\n",
       Screen(Left + 6, Item + Checked * 32 + 16), Hot);
    MenuMouse(Menu, WM_MOUSEMOVE, 0, 0);
    ok(Screen(Left + 6, Item + Checked * 32 + 16) == Hot,
       "A pointer that did not move takes the highlight from the checked item: 0x%06lx instead of 0x%06lx\n",
       Screen(Left + 6, Item + Checked * 32 + 16), Hot);
    ok(ScreenInked(Left + 14, Left + 30, Item + Checked * 32, Item + Checked * 32 + 32, Hot),
       "The checked item has no check mark in its 16 pixel icon column\n");
    ok(!ScreenInked(Left + 14, Left + 30, Item + Other * 32, Item + Other * 32 + 32, Body),
       "An unchecked item draws in the icon column\n");
    ok(!ScreenInked(Left + 30, Left + 42, Item + Other * 32, Item + Other * 32 + 32, Body) &&
           ScreenInked(Left + 42, Left + 62, Item + Other * 32, Item + Other * 32 + 32, Body),
       "The item label does not start 42 pixels inside the menu\n");
    MenuMouse(Menu, WM_MOUSEMOVE, Left + 40, Middle);
    ok(Screen(Left + 6, Middle) == Hot && Screen(Left + 6, Item + Checked * 32 + 16) == Body,
       "The hovered item reads 0x%06lx instead of 0x%06lx, the checked one 0x%06lx\n", Screen(Left + 6, Middle), Hot,
       Screen(Left + 6, Item + Checked * 32 + 16));
    MenuMouse(Menu, WM_LBUTTONDOWN, Left + 40, Middle);
    ok(Screen(Left + 6, Middle) == Pressed, "The pressed item reads 0x%06lx instead of 0x%06lx\n",
       Screen(Left + 6, Middle), Pressed);
    MenuMouse(Menu, WM_LBUTTONUP, Left + 40, Middle);
    Chosen = (INT)SendMessageW(Select, CB_GETCURSEL, 0, 0);
    ok(Chosen == Other, "Clicking item %ld chose %d\n", Other, Chosen);
    ok(!FindWindowW(L"LiberNTSettingsMenu", NULL) && SendMessageW(Select, CB_GETDROPPEDSTATE, 0, 0) == FALSE,
       "The menu flyout stays open after a choice\n");
Restore:
    if (FindWindowW(L"LiberNTSettingsMenu", NULL))
        SendMessageW(Select, CB_SHOWDROPDOWN, FALSE, 0);
    SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_IMEASURE, Measure);
    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)(ULONG_PTR)Animate, 0);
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

static VOID
TestClockMenuRefresh(VOID)
{
    SETTINGS Settings;
    FOUND Found = { 0 };
    HWND Menu, Select = NULL;
    UINT i;

    if (!OpenSettings(L"ms-settings:dateandtime", &Settings))
        goto Done;
    Found.Parent = Settings.Window;
    Found.Class = L"ComboBox";
    EnumChildWindows(Settings.Window, FindControls, (LPARAM)&Found);
    for (i = 0; i < Found.Count; ++i)
    {
        if (SendMessageW(Found.Item[i], CB_GETCOUNT, 0, 0) > 20)
        {
            Select = Found.Item[i];
            break;
        }
    }
    ok(Select != NULL, "The time zone drop-down was not found\n");
    if (!Select)
        goto Done;

    Menu = OpenMenu(Select);
    ok(Menu != NULL, "The time zone menu did not open\n");
    if (!Menu)
        goto Done;

    SendMessageW(Settings.Window, WM_TIMER, 1, 0);
    ok(IsWindow(Select) && IsWindow(Menu), "The clock refresh did not preserve the time zone control and menu\n");
    SendMessageW(Settings.Window, WM_TIMER, 2, 0);
    ok(IsWindow(Select) && IsWindow(Menu), "The settings refresh did not preserve the time zone control and menu\n");

    SendMessageW(Settings.Window, WM_THEMECHANGED, 0, 0);
    ok(!IsWindow(Menu), "Rebuilding the Settings window left an orphaned time zone menu\n");
    ok(IsWindow(Settings.Window), "Rebuilding the Settings window closed it\n");

Done:
    CloseSettings(&Settings);
}

START_TEST(SettingsControls)
{
    WCHAR Global[MAX_PATH];
    DWORD Apps, System;

    BeginBuiltinTheme(Global, sizeof(Global));
    Apps = SetMode(L"AppsUseLightTheme", 1);
    System = SetMode(L"SystemUsesLightTheme", 1);
    TestSwitches();
    TestSelect();
    TestMenu();
    TestClockMenuRefresh();
    SetMode(L"AppsUseLightTheme", Apps);
    SetMode(L"SystemUsesLightTheme", System);
    EndBuiltinTheme(Global);
}
