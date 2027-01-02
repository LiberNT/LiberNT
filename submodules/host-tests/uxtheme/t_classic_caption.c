/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Eligibility and hit testing of extended caption buttons
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/uxtheme/nonclient.c"
#include <hostcheck.h>
#include <hostuser32.h>

#define WINDOW ((HWND)(ULONG_PTR)1)

BOOL g_bThemeHooksActive = TRUE;
static WND_DATA Data;
static BOOL Themed, Alpha = TRUE;
static ULONG_PTR Top, Policy;

BOOL WINAPI IsThemeActive(void) { return Themed; }
BOOL UXTHEME_IsAppThemed(void) { return Themed; }
DWORD WINAPI GetThemeAppProperties(void) { return STAP_ALLOW_NONCLIENT; }
PTHEME_CLASS MSSTYLES_OpenThemeClass(LPCWSTR App, LPCWSTR Classes, UINT Dpi) { return Themed ? (PTHEME_CLASS)&Data : NULL; }
HRESULT MSSTYLES_CloseThemeClass(PTHEME_CLASS Class) { HOST_CHECK(Class == (PTHEME_CLASS)&Data); return S_OK; }
HRESULT WINAPI GetThemeBool(HTHEME Theme, int Part, int State, int Property, BOOL *Value) { HOST_CHECK(Property == TMT_COMPOSITED); *Value = TRUE; return S_OK; }
PWND_DATA ThemeGetWndData(HWND Window) { return &Data; }

HANDLE WINAPI
GetPropW(HWND Window, LPCWSTR Name)
{
    if (!wcscmp(Name, DWM_PROP_NC_RENDERING_POLICY))
        return (HANDLE)Policy;
    HOST_CHECK(!wcscmp(Name, DWM_PROP_FRAME_ALPHA) || !wcscmp(Name, DWM_PROP_BACKDROP_NC_EXTEND));
    return (HANDLE)(wcscmp(Name, DWM_PROP_FRAME_ALPHA) ? Top : (ULONG_PTR)Alpha);
}

int WINAPI
GetSystemMetrics(int Metric)
{
    return Metric == SM_CXSMSIZE || Metric == SM_CYSMSIZE ? 16 : 20;
}

#define Check(Match, Name) HOST_CHECK_MSG(Match, "%s (themed %d, encoded margin %u)", Name, Themed, (unsigned)Top)

int
main(void)
{
    WINDOWINFO wi = {sizeof(wi), {100, 100, 580, 420}, {100, 100, 580, 420},
                     WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX, 0, 0, 4, 4};
    const RECT Styled = {434, 0, 480, 40};
    LONG Bottom;

    Data.rcCaptionButtons[CLOSEBUTTON] = Styled;
    for (Themed = FALSE; Themed <= TRUE; Themed++)
    {
        g_bThemeHooksActive = Themed;
        Bottom = Themed ? 40 : 22;
        Top = 0;
        Check(!ThemeDwmHasCaptionButtons(WINDOW, &wi), "no extension");
        Top = 2;
        Check(!ThemeDwmHasCaptionButtons(WINDOW, &wi), "one pixel");
        Top = Bottom;
        Check(!ThemeDwmHasCaptionButtons(WINDOW, &wi), "one pixel short");
        Top = Bottom + 1;
        Check(ThemeDwmHasCaptionButtons(WINDOW, &wi), "exact fit");
        Top = 49;
        Check(ThemeDwmHasCaptionButtons(WINDOW, &wi), "extra space");
        Policy = DWM_NC_RENDERING_DISABLED;
        Check(!ThemeDwmHasCaptionButtons(WINDOW, &wi), "a frame the program draws itself");
        Policy = 0;
        wi.dwStyle |= WS_CHILD;
        Check(!ThemeDwmHasCaptionButtons(WINDOW, &wi), "child");
        wi.dwStyle &= ~WS_CHILD;
        Alpha = FALSE;
        Check(!ThemeDwmHasCaptionButtons(WINDOW, &wi), "no alpha");
        Alpha = TRUE;
        wi.rcClient.top += 40;
        Top = 0;
        Check(ThemeDwmHasCaptionButtons(WINDOW, &wi) == Themed, "ordinary caption");
        wi.rcClient.top -= 40;
    }
    Themed = g_bThemeHooksActive = FALSE;
    Top = 49;
    Check(ThemeHitTestCaptionButtons(WINDOW, &wi, (POINT){566, 112}) == HTCLOSE, "close");
    Check(ThemeHitTestCaptionButtons(WINDOW, &wi, (POINT){546, 112}) == HTMAXBUTTON, "maximize");
    Check(ThemeHitTestCaptionButtons(WINDOW, &wi, (POINT){528, 112}) == HTMINBUTTON, "minimize");
    wi.dwExStyle = WS_EX_LAYOUTRTL;
    Check(ThemeHitTestCaptionButtons(WINDOW, &wi, (POINT){113, 112}) == HTCLOSE, "mirrored close");
    wi.dwExStyle = WS_EX_TOOLWINDOW;
    Check(ThemeHitTestCaptionButtons(WINDOW, &wi, (POINT){546, 112}) == HTNOWHERE, "tool window");
    Check(!memcmp(&Styled, &Data.rcCaptionButtons[CLOSEBUTTON], sizeof(Styled)), "preserve themed cache");
    return HOST_CHECK_DONE();
}
