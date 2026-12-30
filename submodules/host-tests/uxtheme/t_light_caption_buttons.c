/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DWM draws the caption buttons of a light window itself while the widget style is dark
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../../../dll/win32/uxtheme/nonclient.c"

#include <stdio.h>

#define FAKE_THEME ((HTHEME)(ULONG_PTR)0x4000)

static BOOL WidgetsDarkStyle;
static ULONG Opens, Draws, Closes;
static int Failures;

#define CHECK(Condition) \
    do { if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

HTHEME UXTHEME_OpenNcThemeData(HWND hwnd, LPCWSTR pszClassList, DWORD flags) { ++Opens; return FAKE_THEME; }

BOOL UXTHEME_WidgetStyleDrawsFrames(VOID) { return TRUE; }
BOOL UXTHEME_WidgetStyleIsDark(VOID) { return WidgetsDarkStyle; }
HRESULT WINAPI DrawThemeBackground(HTHEME hTheme, HDC hdc, int iPartId, int iStateId, const RECT *pRect, const RECT *pClipRect) { ++Draws; return S_OK; }
HRESULT WINAPI CloseThemeData(HTHEME hTheme) { ++Closes; return S_OK; }
DPI_AWARENESS_CONTEXT WINAPI SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT Context) { return NULL; }

static VOID
CheckButton(BOOL Dark, BOOL DarkStyle)
{
    RECT Rect = { 0, 0, 46, 32 };
    BOOL Themed = Dark || !DarkStyle;

    Opens = Draws = Closes = 0;
    WidgetsDarkStyle = DarkStyle;
    CHECK(ThemeDwmDrawCaptionButton((HDC)(ULONG_PTR)0x5000, &Rect, 0, 0, TRUE, Dark) == Themed);
    CHECK(Opens == (Themed ? 1u : 0u));
    CHECK(Draws == (Themed ? 1u : 0u));
    CHECK(Closes == Opens);
}

int
main(void)
{
    CheckButton(FALSE, TRUE);
    CheckButton(TRUE, TRUE);
    CheckButton(FALSE, FALSE);
    CheckButton(TRUE, FALSE);
    printf("%d failures\n", Failures);
    return Failures != 0;
}
