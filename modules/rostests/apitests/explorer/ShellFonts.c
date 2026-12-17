/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Independent Start menu and themed clock font sizes
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include "../../../../base/shell/explorer/shellfonts.h"

static LONG Measure(HDC Dc, HFONT Font, LONG Expected)
{
    LOGFONTW Face;
    TEXTMETRICW Metrics;
    HGDIOBJ Previous;
    LONG Height = 0;

    ok(Font != NULL, "Failed to create font\n");
    if (!Font)
        return 0;
    Previous = SelectObject(Dc, Font);
    if (Previous && GetObjectW(GetCurrentObject(Dc, OBJ_FONT), sizeof(Face), &Face) &&
        GetTextMetricsW(Dc, &Metrics))
    {
        ok(Face.lfHeight == Expected, "Expected height %ld, got %ld\n", Expected, Face.lfHeight);
        Height = Metrics.tmHeight;
    }
    else
        ok(FALSE, "Cannot measure selected font\n");
    if (Previous)
        SelectObject(Dc, Previous);
    DeleteObject(Font);
    return Height;
}

static void CheckLayout(HDC Dc, INT Dpi, LONG Menu, LONG Caption)
{
    NONCLIENTMETRICSW Metrics = {0};
    LOGFONTW Face;
    LONG MenuLine, ClockLine;
    RECT Icon, Text, Cell = {0, 0, MulDiv(88, Dpi, 96), MulDiv(84, Dpi, 96) - MulDiv(4, Dpi, 96)};

    Metrics.lfMenuFont.lfHeight = -MulDiv(Menu, Dpi, 96);
    Metrics.lfCaptionFont.lfHeight = -MulDiv(Caption, Dpi, 96);
    MenuLine = Measure(Dc, ShellMenuFont(&Metrics, Dpi, &Face), -MulDiv(min(Menu, 16), Dpi, 96));
    ClockLine = Measure(Dc, ShellClockFont(&Metrics, Dpi), -MulDiv(min(Caption, 16), Dpi, 96));
    ShellTileLayout(Dpi, MenuLine, &Cell, &Icon, &Text);
    ok(Icon.top >= Cell.top && Icon.bottom <= Text.top && Icon.left >= Cell.left &&
       Icon.right <= Cell.right, "Icon outside tile or overlapping label at %d DPI\n", Dpi);
    ok(Text.bottom - Text.top >= 2 * MenuLine, "Two %ld px lines exceed %ld px at %d DPI\n",
       MenuLine, Text.bottom - Text.top, Dpi);
    ok(2 * ClockLine + MulDiv(2, Dpi, 96) <= MulDiv(48, Dpi, 96),
       "Two clock lines of %ld px overflow at %d DPI\n", ClockLine, Dpi);
}

static BOOL CALLBACK FindClock(HWND Window, LPARAM Param)
{
    WCHAR ClassName[64];
    if (GetClassNameW(Window, ClassName, ARRAYSIZE(ClassName)) && !lstrcmpW(ClassName, L"TrayClockWClass"))
    {
        *(HWND *)Param = Window;
        return FALSE;
    }
    return TRUE;
}

static BOOL Apply(HWND Tray, HWND Start, NONCLIENTMETRICSW *Metrics)
{
    if (!SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(*Metrics), Metrics, 0))
        return FALSE;
    SendMessageW(Tray, WM_SETTINGCHANGE, SPI_SETNONCLIENTMETRICS, 0);
    SendMessageW(Start, WM_SETTINGCHANGE, SPI_SETNONCLIENTMETRICS, 0);
    return TRUE;
}

static void CheckSession(void)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    HWND Start = FindWindowW(L"StartMenu2", NULL);
    HWND Edit, Clock = NULL;
    NONCLIENTMETRICSW Original = {0}, Metrics;
    RECT Small = {0}, Large = {0};
    LRESULT Initial, Changed;
    INT Dpi;

    if (!is_reactos() || !Tray || !Start || !IsThemeActive())
    {
        skip("Requires a running themed LiberNT Start menu and taskbar\n");
        return;
    }
    Edit = FindWindowExW(Start, NULL, L"Edit", NULL);
    EnumChildWindows(Tray, FindClock, (LPARAM)&Clock);
    Original.cbSize = sizeof(Original);
    if (!Edit || !Clock || !SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Original), &Original, 0))
    {
        skip("Cannot inspect Start, clock or non-client metrics\n");
        return;
    }

    /* Change session metrics only. Do not persist them or broadcast to other applications. */
    Dpi = GetDpiForWindow(Tray);
    Metrics = Original;
    Metrics.lfMenuFont.lfHeight = Metrics.lfCaptionFont.lfHeight = -MulDiv(12, Dpi, 96);
    if (!Apply(Tray, Start, &Metrics))
    {
        skip("Cannot set non-client metrics\n");
        return;
    }
    Initial = SendMessageW(Edit, WM_GETFONT, 0, 0);
    GetClientRect(Clock, &Small);
    Metrics.lfMenuFont.lfHeight = -MulDiv(16, Dpi, 96);
    ok(Apply(Tray, Start, &Metrics), "Failed to set menu font\n");
    Changed = SendMessageW(Edit, WM_GETFONT, 0, 0);
    ok(Changed && Changed != Initial, "Start retained the old font\n");
    GetClientRect(Clock, &Large);
    ok(Small.right == Large.right, "Menu font changed clock width\n");
    Metrics.lfCaptionFont.lfHeight = -MulDiv(16, Dpi, 96);
    ok(Apply(Tray, Start, &Metrics), "Failed to set caption font\n");
    ok(SendMessageW(Edit, WM_GETFONT, 0, 0) == Changed, "Caption change replaced Start font\n");
    GetClientRect(Clock, &Large);
    ok(Large.right > Small.right, "Clock width %ld -> %ld\n", Small.right, Large.right);
    Metrics = Original;
    ok(Apply(Tray, Start, &Metrics), "Failed to restore session metrics\n");
    ok(SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0) &&
       Metrics.lfMenuFont.lfHeight == Original.lfMenuFont.lfHeight &&
       Metrics.lfCaptionFont.lfHeight == Original.lfCaptionFont.lfHeight,
       "Menu or caption height was not restored\n");
}

START_TEST(ShellFonts)
{
    HDC Dc = CreateCompatibleDC(NULL);
    INT Dpi;

    ok(Dc != NULL, "Cannot create measurement DC\n");
    if (Dc)
    {
        for (Dpi = 96; Dpi <= 144; Dpi += 48)
        {
            CheckLayout(Dc, Dpi, 12, 12);
            CheckLayout(Dc, Dpi, 16, 12);
            CheckLayout(Dc, Dpi, 12, 16);
            CheckLayout(Dc, Dpi, 20, 20);
        }
        DeleteDC(Dc);
    }
    CheckSession();
}
