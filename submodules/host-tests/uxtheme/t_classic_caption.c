/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Eligibility and hit testing of extended caption buttons
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef int BOOL, INT, HWND;
typedef int32_t LONG, LRESULT;
typedef int64_t LONGLONG;
typedef uintptr_t ULONG_PTR;
typedef void VOID;
typedef struct { LONG x, y; } POINT;
typedef struct { LONG left, top, right, bottom; } RECT;
typedef struct
{
    RECT rcWindow, rcClient;
    unsigned dwStyle, dwExStyle, cxWindowBorders, cyWindowBorders;
} WINDOWINFO;
typedef struct { RECT rcCaptionButtons[4]; } WND_DATA, *PWND_DATA;

enum { FALSE, TRUE };
enum { CLOSEBUTTON, MAXBUTTON, MINBUTTON, HELPBUTTON };
enum { HTNOWHERE, HTCLOSE, HTMAXBUTTON, HTMINBUTTON, HTHELP };
enum { DWM_PROP_FRAME_ALPHA, DWM_PROP_BACKDROP_NC_EXTEND };
enum { SM_CXSIZE, SM_CYSIZE, SM_CXSMSIZE, SM_CYSMSIZE, SM_CYCAPTION, SM_CYSMCAPTION };
enum
{
    WS_CAPTION = 1, WS_SYSMENU = 2, WS_CHILD = 4, WS_MINIMIZE = 8,
    WS_MINIMIZEBOX = 16, WS_MAXIMIZEBOX = 32, WS_EX_NOREDIRECTIONBITMAP = 64,
    WS_EX_TOOLWINDOW = 128, WS_EX_LAYOUTRTL = 256, STAP_ALLOW_NONCLIENT = 512
};

static WND_DATA Data;
static BOOL Themed, Alpha = TRUE, g_bThemeHooksActive = TRUE;
static unsigned Top, Cases, Failures;
#define IsThemeActive() Themed
#define UXTHEME_IsAppThemed() Themed
#define GetThemeAppProperties() STAP_ALLOW_NONCLIENT
#define ThemeHasCompositedFrame() Themed
#define ThemeGetWndData(hwnd) (&Data)
#define ThemeCalculateCaptionButtonsPosEx(wi, hwnd, theme, height) ((void)(height))
#define GetPropW(hwnd, prop) ((prop) == DWM_PROP_FRAME_ALPHA ? (unsigned)Alpha : Top)
#define GetSystemMetrics(metric) ((metric) == SM_CXSMSIZE || (metric) == SM_CYSMSIZE ? 16 : 20)
#define ZeroMemory(ptr, size) memset(ptr, 0, size)
#define SetRect(r, l, t, x, y) (*(r) = (RECT){(l), (t), (x), (y)})
#define IsRectEmpty(r) ((r)->right <= (r)->left || (r)->bottom <= (r)->top)
#define PtInRect(r, p) ((p).x >= (r)->left && (p).x < (r)->right && (p).y >= (r)->top && (p).y < (r)->bottom)

#include "classic_caption.h"

static void
Check(BOOL Match, const char *Name)
{
    Cases++;
    if (!Match)
    {
        fprintf(stderr, "%s (themed %d, encoded margin %u)\n", Name, Themed, Top);
        Failures++;
    }
}

int
main(void)
{
    WINDOWINFO wi = {{100, 100, 580, 420}, {100, 100, 580, 420},
                     WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX, 0, 4, 4};
    const RECT Styled = {434, 0, 480, 40};
    LONG Bottom;

    Data.rcCaptionButtons[CLOSEBUTTON] = Styled;
    for (Themed = FALSE; Themed <= TRUE; Themed++)
    {
        g_bThemeHooksActive = Themed;
        Bottom = Themed ? 40 : 22;
        Top = 0;
        Check(!ThemeDwmHasCaptionButtons(1, &wi), "no extension");
        Top = 2;
        Check(!ThemeDwmHasCaptionButtons(1, &wi), "one pixel");
        Top = Bottom;
        Check(!ThemeDwmHasCaptionButtons(1, &wi), "one pixel short");
        Top = Bottom + 1;
        Check(ThemeDwmHasCaptionButtons(1, &wi), "exact fit");
        Top = 49;
        Check(ThemeDwmHasCaptionButtons(1, &wi), "extra space");
        wi.dwStyle |= WS_CHILD;
        Check(!ThemeDwmHasCaptionButtons(1, &wi), "child");
        wi.dwStyle &= ~WS_CHILD;
        Alpha = FALSE;
        Check(!ThemeDwmHasCaptionButtons(1, &wi), "no alpha");
        Alpha = TRUE;
        wi.rcClient.top += 40;
        Top = 0;
        Check(ThemeDwmHasCaptionButtons(1, &wi) == Themed, "ordinary caption");
        wi.rcClient.top -= 40;
    }
    Themed = g_bThemeHooksActive = FALSE;
    Top = 49;
    Check(ThemeHitTestCaptionButtons(1, &wi, (POINT){566, 112}) == HTCLOSE, "close");
    Check(ThemeHitTestCaptionButtons(1, &wi, (POINT){546, 112}) == HTMAXBUTTON, "maximize");
    Check(ThemeHitTestCaptionButtons(1, &wi, (POINT){528, 112}) == HTMINBUTTON, "minimize");
    wi.dwExStyle = WS_EX_LAYOUTRTL;
    Check(ThemeHitTestCaptionButtons(1, &wi, (POINT){113, 112}) == HTCLOSE, "mirrored close");
    wi.dwExStyle = WS_EX_TOOLWINDOW;
    Check(ThemeHitTestCaptionButtons(1, &wi, (POINT){546, 112}) == HTNOWHERE, "tool window");
    Check(!memcmp(&Styled, &Data.rcCaptionButtons[CLOSEBUTTON], sizeof(Styled)), "preserve themed cache");
    printf("%u cases, %u failures\n", Cases, Failures);
    return Failures != 0;
}
