/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that Settings paints black where its extended frame shows the material
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <libernt/dwmframe.h>
#include <libernt/lnttheme.h>
#include <uxtheme.h>
#include <vssym32.h>
#include "backdrop.h"

typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(VOID);
typedef HRESULT (WINAPI *PFN_DWM_GET_ATTRIBUTE)(HWND, DWORD, PVOID, DWORD);
typedef HRESULT (WINAPI *PFN_APPLY_THEME)(PCWSTR);
typedef HRESULT (WINAPI *PFN_CLEAR_THEME)(VOID);

#define PERSONALIZE_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"

static const PCWSTR LightValues[] = { L"AppsUseLightTheme", L"SystemUsesLightTheme" };

typedef struct _GLASS_STATE
{
    WCHAR Theme[MAX_PATH];
    DWORD Light[2];
    BOOL HadLight[2];
    ANIMATIONINFO Animation;
    POINT Cursor;
} GLASS_STATE;

static DWORD
ChooseGlassSetting(PCWSTR Title, PCWSTR Option)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Code = MAXDWORD;

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest settings-choose personalization \"%s\" \"%s\"", Path, Title, Option);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
        return GetLastError();
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

static DWORD
ChooseGlassTheme(PCWSTR Option)
{
    return ChooseGlassSetting(L"Theme", Option);
}

static VOID
SaveGlassState(GLASS_STATE *State)
{
    DWORD Size = sizeof(State->Theme);

    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, State->Theme,
                     &Size) != ERROR_SUCCESS)
        State->Theme[0] = UNICODE_NULL;
    for (UINT I = 0; I < _countof(LightValues); I++)
    {
        Size = sizeof(State->Light[I]);
        State->HadLight[I] = RegGetValueW(HKEY_CURRENT_USER, PERSONALIZE_KEY, LightValues[I], RRF_RT_REG_DWORD, NULL,
                                          &State->Light[I], &Size) == ERROR_SUCCESS;
    }
    State->Animation.cbSize = sizeof(State->Animation);
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(State->Animation), &State->Animation, 0);
    GetCursorPos(&State->Cursor);
}

static VOID
RestoreGlassState(const GLASS_STATE *State)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY_THEME pApply = Engine ? (PFN_APPLY_THEME)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR_THEME pClear = Engine ? (PFN_CLEAR_THEME)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    ANIMATIONINFO Animation = State->Animation;

    ChooseGlassSetting(L"Theme mode", State->HadLight[0] && State->Light[0] ? L"Light" : L"Dark");
    if (pClear)
        pClear();
    if (pApply && State->Theme[0])
        pApply(State->Theme);
    for (UINT I = 0; I < _countof(LightValues); I++)
    {
        if (State->HadLight[I])
            RegSetKeyValueW(HKEY_CURRENT_USER, PERSONALIZE_KEY, LightValues[I], REG_DWORD, &State->Light[I],
                            sizeof(State->Light[I]));
        else
            RegDeleteKeyValueW(HKEY_CURRENT_USER, PERSONALIZE_KEY, LightValues[I]);
    }
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Animation), &Animation, 0);
    SetCursorPos(State->Cursor.x, State->Cursor.y);
    if (Engine)
        FreeLibrary(Engine);
}

static HWND
FindLaunchedSettings(DWORD ProcessId)
{
    HWND Window = NULL;
    DWORD Owner;

    while ((Window = FindWindowExW(NULL, Window, L"LiberNTSettingsWindow", NULL)) != NULL)
    {
        Owner = 0;
        if (GetWindowThreadProcessId(Window, &Owner) && Owner == ProcessId)
            break;
    }
    return Window;
}

static BOOL
SettingsAlreadyOpen(VOID)
{
    if (!FindWindowW(L"LiberNTSettingsWindow", NULL))
        return FALSE;
    skip("A Settings window is already open, and a new launch would only forward to it\n");
    return TRUE;
}

START_TEST(SettingsGlassBand)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_FLUSH pFlush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    PFN_DWM_GET_ATTRIBUTE pGet = DwmApi ? (PFN_DWM_GET_ATTRIBUTE)GetProcAddress(DwmApi, "DwmGetWindowAttribute") : NULL;
    WCHAR Path[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    ANIMATIONINFO Still = { sizeof(Still), 0 };
    GLASS_STATE State;
    HWND Window;

    ok(pFlush && pGet, "dwmapi.dll misses DwmFlush or DwmGetWindowAttribute\n");
    if (!pFlush || !pGet || SettingsAlreadyOpen())
        return;
    SaveGlassState(&State);
    ok(ChooseGlassTheme(L"Earzu") == 0, "The Earzu theme could not be chosen\n");
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Still), &Still, 0);
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        skip("systemsettings.exe did not start: %lu\n", GetLastError());
        RestoreGlassState(&State);
        return;
    }
    WaitForInputIdle(Info.hProcess, INFINITE);
    Window = FindLaunchedSettings(Info.dwProcessId);
    ok(Window != NULL, "The Settings window is missing\n");
    if (Window)
    {
        UINT_PTR Key = (UINT_PTR)GetPropW(Window, DWM_PROP_BACKDROP_COLOR);
        RECT Client;
        POINT Probe;
        COLORREF Surface, Screen;
        HDC Dc;

        SetWindowPos(Window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        GetClientRect(Window, &Client);
        Probe.x = MulDiv(4, GetDpiForWindow(Window), 96);
        Probe.y = Client.bottom - MulDiv(24, GetDpiForWindow(Window), 96);
        Dc = GetDC(Window);
        Surface = GetPixel(Dc, Probe.x, Probe.y);
        ReleaseDC(Window, Dc);
        pFlush();
        ClientToScreen(Window, &Probe);
        Dc = GetDC(NULL);
        Screen = GetPixel(Dc, Probe.x, Probe.y);
        ReleaseDC(NULL, Dc);
        ok(Key != 0, "The Earzu Settings window has no material key\n");
        ok(Surface == RGB(0, 0, 0),
           "The glass sidebar paints 0x%06lx instead of black where its extended frame shows the material (key "
           "0x%06lx)\n", Surface, Key ? (ULONG)(Key - 1) : 0);
        ok(Screen != RGB(0, 0, 0) && (!Key || Screen != (COLORREF)(Key - 1)),
           "The glass sidebar shows 0x%06lx on screen instead of the material\n", Screen);
        {
            HWND Tree = FindWindowExW(Window, NULL, L"SysTreeView32", NULL);
            LONG Row = Tree ? (LONG)SendMessageW(Tree, TVM_GETITEMHEIGHT, 0, 0) : 0;
            RECT TreeClient = { 0 };
            POINT Item;

            ok(Tree != NULL && Row > 0 && GetClientRect(Tree, &TreeClient) && TreeClient.bottom > 2 * Row,
               "The Settings navigation list is missing\n");
            ok(!Tree || SendMessageW(Tree, TVM_GETBKCOLOR, 0, 0) == RGB(0, 0, 0),
               "The navigation list erases with 0x%06Ix instead of black on the glass sidebar\n",
               Tree ? (UINT_PTR)SendMessageW(Tree, TVM_GETBKCOLOR, 0, 0) : 0);
            if (Tree && Row > 0 && TreeClient.bottom > 2 * Row)
            {
                Item.x = TreeClient.right - MulDiv(3, GetDpiForWindow(Window), 96);
                Item.y = Row + Row / 2;
                Dc = GetDC(Tree);
                Surface = GetPixel(Dc, Item.x, Item.y);
                ReleaseDC(Tree, Dc);
                ClientToScreen(Tree, &Item);
                Dc = GetDC(NULL);
                Screen = GetPixel(Dc, Item.x, Item.y);
                ReleaseDC(NULL, Dc);
                ok(Surface == RGB(0, 0, 0),
                   "The navigation list paints 0x%06lx instead of black on the glass sidebar (key 0x%06lx)\n", Surface,
                   Key ? (ULONG)(Key - 1) : 0);
                ok(Screen != RGB(0, 0, 0) && (!Key || Screen != (COLORREF)(Key - 1)),
                   "The navigation list shows 0x%06lx on screen instead of the material\n", Screen);
            }
        }
        {
            RECT Bounds = { 0 }, Frame = { 0 };
            COLORREF Strip = CLR_INVALID, Button = CLR_INVALID;
            LONG Inset = MulDiv(2, GetDpiForWindow(Window), 96);

            ok(pGet(Window, DWMWA_CAPTION_BUTTON_BOUNDS, &Bounds, sizeof(Bounds)) == S_OK && GetWindowRect(Window, &Frame),
               "The caption button bounds could not be read\n");
            Dc = GetDC(NULL);
            Strip = GetPixel(Dc, Frame.left + Bounds.left - 4 * Inset, Frame.top + Bounds.top + Inset);
            Button = GetPixel(Dc, Frame.left + Bounds.left + Inset, Frame.top + Bounds.top + Inset);
            ReleaseDC(NULL, Dc);
            ok(Button == Strip,
               "The minimize button shows 0x%06lx behind its glyph instead of the opaque title strip 0x%06lx it sits on\n",
               Button, Strip);
        }
        PostMessageW(Window, WM_CLOSE, 0, 0);
    }
    else
        TerminateProcess(Info.hProcess, 1);
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    RestoreGlassState(&State);
}

static LONG
Luma(COLORREF Color)
{
    return (GetRValue(Color) * 299 + GetGValue(Color) * 587 + GetBValue(Color) * 114) / 1000;
}

static VOID
CheckGlassEdge(HWND Window, PCSTR Name, LONG Left, LONG Top, LONG Width, LONG Height)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB } };
    HDC Dc = GetDC(Window), Memory = CreateCompatibleDC(Dc);
    ULONG *Pixels = NULL;
    HBITMAP Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (void **)&Pixels, NULL, 0);
    LONG Partial = 0, Invalid = 0;

    ok(Bitmap && Pixels && Memory, "Cannot read the %s edge\n", Name);
    if (Bitmap && Pixels && Memory)
    {
        HGDIOBJ Old = SelectObject(Memory, Bitmap);

        ok(BitBlt(Memory, 0, 0, Width, Height, Dc, Left, Top, SRCCOPY), "Cannot copy the %s edge\n", Name);
        GdiFlush();
        for (LONG I = 0; I < Width * Height; I++)
        {
            ULONG Pixel = Pixels[I], Alpha = Pixel >> 24;

            if (Alpha && Alpha < 255)
            {
                Partial++;
                Invalid += GetRValue(Pixel) > Alpha || GetGValue(Pixel) > Alpha || GetBValue(Pixel) > Alpha;
            }
        }
        ok(Partial && !Invalid, "The %s edge has %ld partial pixels, %ld incorrectly premultiplied\n", Name, Partial, Invalid);
        SelectObject(Memory, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (Memory)
        DeleteDC(Memory);
    ReleaseDC(Window, Dc);
}

static VOID
CheckGlassLabel(PCWSTR Theme, PCWSTR Mode, PFN_DWM_FLUSH pFlush)
{
    WCHAR Path[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    HWND Window, Tree;

    ok(ChooseGlassTheme(Theme) == 0, "The %ls theme could not be chosen\n", Theme);
    if (Mode)
        ok(ChooseGlassSetting(L"Theme mode", Mode) == 0, "The %ls theme mode could not be chosen\n", Mode);
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        skip("systemsettings.exe did not start: %lu\n", GetLastError());
        return;
    }
    WaitForInputIdle(Info.hProcess, INFINITE);
    Window = FindLaunchedSettings(Info.dwProcessId);
    Tree = Window ? FindWindowExW(Window, NULL, L"SysTreeView32", NULL) : NULL;
    ok(Tree != NULL, "Under %ls the Settings navigation list is missing\n", Theme);
    if (Tree)
    {
        const UINT Dpi = GetDpiForWindow(Window);
        const LONG Row = (LONG)SendMessageW(Tree, TVM_GETITEMHEIGHT, 0, 0);
        LONG Left = MulDiv(42, Dpi, 96), Right, Top = -1, Bottom = -1, Worst = -1000, Darkest = 1000, Glass = 0;
        POINT Origin = { 0, 0 }, Bad = { -1, -1 };
        COLORREF BadColor = 0, BadGlass = 0;
        RECT Client;
        HDC Surface, Dc;

        SetWindowPos(Window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        GetClientRect(Tree, &Client);
        Right = Client.right - MulDiv(20, Dpi, 96);
        ClientToScreen(Tree, &Origin);
        SetCursorPos(Origin.x + Client.right + MulDiv(200, Dpi, 96), Origin.y + Client.bottom);
        RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        pFlush();
        if (!lstrcmpW(Theme, L"Breeze"))
        {
            POINT Nav = Origin;
            LONG Radius = MulDiv(8, Dpi, 96), Caption = MulDiv(48, Dpi, 96);

            ScreenToClient(Window, &Nav);
            CheckGlassEdge(Window, "avatar", MulDiv(18, Dpi, 96), Caption + Radius, MulDiv(44, Dpi, 96), Radius);
            CheckGlassEdge(Window, "search", Nav.x, Nav.y - MulDiv(42, Dpi, 96), Radius, Radius);
            CheckGlassEdge(Window, "pane", MulDiv(248, Dpi, 96), Caption, Radius, Radius);
            CheckGlassEdge(Tree, "selection", 0, 0, Radius, Radius);
        }
        Surface = GetDC(Tree);
        for (LONG Y = Row + 1; Y < 2 * Row - MulDiv(3, Dpi, 96); Y++)
        {
            for (LONG X = Left; X < Right; X++)
            {
                if (GetPixel(Surface, X, Y) != RGB(0, 0, 0))
                {
                    Top = Top < 0 ? Y : Top;
                    Bottom = Y;
                }
            }
        }
        ok(Row > 0 && Top > Row + 2, "Under %ls the second navigation label draws nothing on the glass\n", Theme);
        Dc = GetDC(NULL);
        for (LONG Y = Top; Top > Row + 2 && Y <= Bottom; Y++)
        {
            for (LONG X = Left; X < Right; X++)
            {
                COLORREF Color, Under;

                if (GetPixel(Surface, X, Y) == RGB(0, 0, 0))
                    continue;
                Color = GetPixel(Dc, Origin.x + X, Origin.y + Y);
                Under = GetPixel(Dc, Origin.x + X, Origin.y + Top - 2);
                Darkest = min(Darkest, Luma(Color) - Luma(Under));
                if (Luma(Color) - Luma(Under) > Worst)
                {
                    Worst = Luma(Color) - Luma(Under);
                    Bad.x = X;
                    Bad.y = Y;
                    BadColor = Color;
                    BadGlass = Under;
                }
                Glass = Luma(Under);
            }
        }
        ReleaseDC(NULL, Dc);
        ReleaseDC(Tree, Surface);
        ok(Darkest < -60, "Under %ls the second navigation label shows no dark text on the glass (luma %ld)\n", Theme, Glass);
        ok(Worst <= 10,
           "Under %ls the second navigation label shows %06lx at %ld,%ld, lighter than the glass %06lx above the text\n",
           Theme, BadColor, Bad.x, Bad.y, BadGlass);
    }
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    else
        TerminateProcess(Info.hProcess, 1);
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

START_TEST(SettingsGlassText)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_FLUSH pFlush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    ANIMATIONINFO Still = { sizeof(Still), 0 };
    GLASS_STATE State;

    ok(pFlush != NULL, "dwmapi.dll misses DwmFlush\n");
    if (!pFlush || SettingsAlreadyOpen())
        return;
    SaveGlassState(&State);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Still), &Still, 0);
    CheckGlassLabel(L"Breeze", NULL, pFlush);
    CheckGlassLabel(L"Oxygen Light", NULL, pFlush);
    CheckGlassLabel(L"LiberNT", L"Light", pFlush);
    RestoreGlassState(&State);
}

START_TEST(SettingsAeroText)
{
    ANIMATIONINFO Still = { sizeof(Still), 0 };
    WCHAR Path[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    GLASS_STATE State;
    HWND Window, Tree, Backdrop;

    if (SettingsAlreadyOpen())
        return;
    SaveGlassState(&State);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Still), &Still, 0);
    ok(ChooseGlassTheme(L"Frutiger Aero") == 0, "The Frutiger Aero theme could not be chosen\n");
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        skip("systemsettings.exe did not start: %lu\n", GetLastError());
        RestoreGlassState(&State);
        return;
    }
    WaitForInputIdle(Info.hProcess, INFINITE);
    Window = FindLaunchedSettings(Info.dwProcessId);
    Tree = Window ? FindWindowExW(Window, NULL, L"SysTreeView32", NULL) : NULL;
    ok(Tree != NULL, "Under Frutiger Aero the Settings navigation list is missing\n");
    if (Tree)
    {
        const UINT Dpi = GetDpiForWindow(Window);
        const LONG Row = (LONG)SendMessageW(Tree, TVM_GETITEMHEIGHT, 0, 0);
        LONG Darkest = 1000, Lightest = -1;
        POINT Origin = { 0, 0 };
        RECT Client;

        SetWindowPos(Window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        Backdrop = PlaceBackdrop(Window, MulDiv(100, Dpi, 96));
        GetClientRect(Tree, &Client);
        ClientToScreen(Tree, &Origin);
        SetCursorPos(Origin.x + Client.right + MulDiv(200, Dpi, 96), Origin.y + Client.bottom);
        RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        if (Backdrop && WaitForFrames())
        {
            HDC Dc = GetDC(NULL);

            for (LONG Y = Row + 1; Y < 2 * Row - MulDiv(3, Dpi, 96); Y++)
            {
                for (LONG X = MulDiv(42, Dpi, 96); X < Client.right - MulDiv(20, Dpi, 96); X++)
                {
                    LONG Light = Luma(GetPixel(Dc, Origin.x + X, Origin.y + Y));

                    Darkest = min(Darkest, Light);
                    Lightest = max(Lightest, Light);
                }
            }
            ReleaseDC(NULL, Dc);
        }
        ok(Lightest - Darkest >= 128,
           "Under Frutiger Aero the second navigation label spans luma %ld to %ld over a black window\n", Darkest, Lightest);
        if (Backdrop)
            DestroyWindow(Backdrop);
    }
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    else
        TerminateProcess(Info.hProcess, 1);
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    RestoreGlassState(&State);
}

START_TEST(SettingsDefaultBand)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_FLUSH pFlush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    ANIMATIONINFO Still = { sizeof(Still), 0 };
    WCHAR Path[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    GLASS_STATE State;
    HWND Window;

    ok(pFlush != NULL, "dwmapi.dll misses DwmFlush\n");
    if (!pFlush || SettingsAlreadyOpen())
        return;
    SaveGlassState(&State);
    ok(ChooseGlassTheme(L"LiberNT") == 0, "The LiberNT theme could not be chosen\n");
    ok(ChooseGlassSetting(L"Theme mode", L"Dark") == 0, "The Dark theme mode could not be chosen\n");
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Still), &Still, 0);
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        skip("systemsettings.exe did not start: %lu\n", GetLastError());
        RestoreGlassState(&State);
        return;
    }
    WaitForInputIdle(Info.hProcess, INFINITE);
    Window = FindLaunchedSettings(Info.dwProcessId);
    ok(Window != NULL, "The Settings window is missing\n");
    if (Window)
    {
        UINT Dpi = GetDpiForWindow(Window);
        HTHEME Metrics = OpenThemeData(NULL, L"LiberNTSettings");
        int Width = 0, Height = 0, Rounding = -1, Composed = 0;
        LONG Band, Radius, Left;

        ok(Metrics != NULL, "The default theme declares no LiberNTSettings metrics\n");
        if (Metrics)
        {
            ok(SUCCEEDED(GetThemeMetric(Metrics, NULL, 0, 0, TMT_WIDTH, &Width)) && Width > 0 &&
                   SUCCEEDED(GetThemeMetric(Metrics, NULL, 0, 0, TMT_HEIGHT, &Height)) && Height > 0 &&
                   SUCCEEDED(GetThemeMetric(Metrics, NULL, 0, 0, TMT_ROUNDCORNERWIDTH, &Rounding)) && Rounding > 0 &&
                   SUCCEEDED(GetThemeMetric(Metrics, NULL, 0, 0, TMT_COMPOSITED, &Composed)) && Composed,
               "The default theme's Settings metrics are width %d, caption %d, radius %d and composed %d\n", Width,
               Height, Rounding, Composed);
            CloseThemeData(Metrics);
        }
        Band = MulDiv(Height > 0 ? Height : 48, Dpi, 96);
        Radius = MulDiv(Rounding > 0 ? Rounding : 8, Dpi, 96);
        Left = MulDiv(Width > 0 ? Width : 248, Dpi, 96);
        RECT Client;
        POINT Probe;
        COLORREF Strip, Corner, Pane, Screen;
        HDC Dc;

        SetWindowPos(Window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        GetClientRect(Window, &Client);
        Probe.x = Client.right - MulDiv(200, Dpi, 96);
        Probe.y = Band / 2;
        Dc = GetDC(Window);
        Strip = GetPixel(Dc, Probe.x, Probe.y);
        Corner = GetPixel(Dc, Left, Band);
        Pane = GetPixel(Dc, Probe.x, Band + Radius + MulDiv(4, Dpi, 96));
        ReleaseDC(Window, Dc);
        pFlush();
        ClientToScreen(Window, &Probe);
        Dc = GetDC(NULL);
        Screen = GetPixel(Dc, Probe.x, Probe.y);
        ReleaseDC(NULL, Dc);
        ok(Strip == RGB(0, 0, 0),
           "The default Settings caption band over the pane paints 0x%06lx instead of black where its extended frame "
           "shows the glass\n", Strip);
        ok(Screen != RGB(0, 0, 0), "The default Settings caption band shows black on screen instead of the glass\n");
        ok(Corner == RGB(0, 0, 0),
           "The default Settings pane paints 0x%06lx at its top-left corner instead of leaving the glass outside its "
           "radius\n", Corner);
        ok(Pane != RGB(0, 0, 0), "The default Settings pane below the caption band is black instead of opaque\n");
        {
            HWND Tree = FindWindowExW(Window, NULL, L"SysTreeView32", NULL);
            BITMAPINFO Bits = { { sizeof(BITMAPINFOHEADER), 0, 0, 1, 32, BI_RGB } };
            LONG Row = MulDiv(40, Dpi, 96), LabelLeft = MulDiv(42, Dpi, 96), Width, Height, X, Y, Ink = 0, Strong = 0;
            RECT TreeClient;
            BYTE *Pixels = NULL;
            HDC TreeDc, Memory;
            HBITMAP Bitmap;

            ok(Tree != NULL && GetClientRect(Tree, &TreeClient) && TreeClient.bottom > 2 * Row,
               "The default Settings navigation list is missing\n");
            if (Tree && TreeClient.bottom > 2 * Row)
            {
                Width = TreeClient.right - LabelLeft;
                Height = Row;
                Bits.bmiHeader.biWidth = Width;
                Bits.bmiHeader.biHeight = -Height;
                RedrawWindow(Tree, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
                TreeDc = GetDC(Tree);
                Memory = CreateCompatibleDC(TreeDc);
                Bitmap = CreateDIBSection(Memory, &Bits, DIB_RGB_COLORS, (void **)&Pixels, NULL, 0);
                if (Bitmap && Pixels)
                {
                    HGDIOBJ Old = SelectObject(Memory, Bitmap);

                    BitBlt(Memory, 0, 0, Width, Height, TreeDc, LabelLeft, Row, SRCCOPY);
                    GdiFlush();
                    for (Y = 0; Y < Height; Y++)
                    {
                        for (X = 0; X < Width; X++)
                        {
                            BYTE Alpha = Pixels[(Y * Width + X) * 4 + 3];

                            Ink += Alpha != 0;
                            Strong += Alpha >= 0xE0;
                        }
                    }
                    SelectObject(Memory, Old);
                }
                if (Bitmap)
                    DeleteObject(Bitmap);
                DeleteDC(Memory);
                ReleaseDC(Tree, TreeDc);
                ok(Ink > 0 && Strong * 3 >= Ink,
                   "The second navigation label on the glass inks %ld pixels of which only %ld are near opaque: its "
                   "strokes fade into the glass\n", Ink, Strong);
            }
        }
        PostMessageW(Window, WM_CLOSE, 0, 0);
    }
    else
        TerminateProcess(Info.hProcess, 1);
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    RestoreGlassState(&State);
}
