/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that DWM draws the window shadow a theme publishes as CSS box-shadow layers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <math.h>
#include <stdlib.h>
#include <libernt/dwmframe.h>
#include <libernt/lntspi.h>

typedef HRESULT(WINAPI *PFN_DWM_FLUSH)(VOID);

#define SHADOW_LEFT   100
#define SHADOW_TOP    40
#define SHADOW_WIDTH  400
#define SHADOW_HEIGHT 200

static double
Cdf(double X)
{
    double Z = fabs(X), T = 1.0 / (1.0 + 0.2316419 * Z);
    double P = 0.39894228 * exp(-0.5 * Z * Z) * T *
               (0.319381530 + T * (-0.356563782 + T * (1.781477937 + T * (-1.821255978 + T * 1.330274429))));

    return X < 0.0 ? P : 1.0 - P;
}

/* CSS: the box offset by y, blurred by a Gaussian of half the blur radius, drawn in black at alpha */
static double
LayerCover(const LNTSHADOWLAYER *Layer, LONG X, LONG Y)
{
    double Sigma = max(0.25, Layer->uBlur / 2.0), Px = X + 0.5, Py = Y + 0.5 - Layer->iOffsetY;
    double Horizontal = Cdf((SHADOW_LEFT + SHADOW_WIDTH - Px) / Sigma) - Cdf((SHADOW_LEFT - Px) / Sigma);
    double Vertical = Cdf((SHADOW_TOP + SHADOW_HEIGHT - Py) / Sigma) - Cdf((SHADOW_TOP - Py) / Sigma);

    return Layer->uAlpha / 255.0 * Horizontal * Vertical;
}

static LONG
ExpectedLevel(const LNTSHADOWLAYER Layers[LNT_SHADOW_LAYERS], LONG X, LONG Y)
{
    return (LONG)floor(255.0 * (1.0 - LayerCover(&Layers[0], X, Y)) * (1.0 - LayerCover(&Layers[1], X, Y)) + 0.5);
}

static LONG
ScreenLevel(LONG X, LONG Y, PFN_DWM_FLUSH pFlush)
{
    HDC Dc;
    COLORREF Color;

    if (pFlush)
    {
        HRESULT Result = pFlush();

        ok(Result == S_OK, "DwmFlush failed: %08lx\n", Result);
    }
    Dc = GetDC(NULL);
    Color = GetPixel(Dc, X, Y);
    ReleaseDC(NULL, Dc);
    return Color == CLR_INVALID ? -1 : (LONG)GetGValue(Color);
}

static LRESULT CALLBACK
WhiteProc(HWND hwnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_ERASEBKGND)
    {
        RECT Rect;

        GetClientRect(hwnd, &Rect);
        FillRect((HDC)wParam, &Rect, (HBRUSH)GetStockObject(WHITE_BRUSH));
        return 1;
    }
    return DefWindowProcW(hwnd, Msg, wParam, lParam);
}

static VOID
CheckShadow(const LNTSHADOWLAYER Layers[LNT_SHADOW_LAYERS], PCSTR State, PFN_DWM_FLUSH pFlush)
{
    static const POINT Points[] = {
        { SHADOW_LEFT + SHADOW_WIDTH / 2, SHADOW_TOP + SHADOW_HEIGHT + 4 },
        { SHADOW_LEFT + SHADOW_WIDTH / 2, SHADOW_TOP + SHADOW_HEIGHT + 20 },
        { SHADOW_LEFT + SHADOW_WIDTH / 2, SHADOW_TOP + SHADOW_HEIGHT + 60 },
        { SHADOW_LEFT + SHADOW_WIDTH / 2, SHADOW_TOP + SHADOW_HEIGHT + 120 },
        { SHADOW_LEFT + SHADOW_WIDTH / 2, SHADOW_TOP - 10 },
        { SHADOW_LEFT + SHADOW_WIDTH + 20, SHADOW_TOP + SHADOW_HEIGHT / 2 },
        { SHADOW_LEFT - 40, SHADOW_TOP + SHADOW_HEIGHT + 30 },
    };
    UINT Index;

    for (Index = 0; Index < _countof(Points); Index++)
    {
        LONG Expected = ExpectedLevel(Layers, Points[Index].x, Points[Index].y);
        LONG Level = ScreenLevel(Points[Index].x, Points[Index].y, pFlush);

        ok(labs(Level - Expected) <= 3, "The %s shadow at %ld,%ld from the window is %ld instead of %ld\n", State,
           Points[Index].x - SHADOW_LEFT, Points[Index].y - SHADOW_TOP, Level, Expected);
    }
}

START_TEST(window_shadow)
{
    static const LNTSHADOWLAYER Active[] = { { 36, 90, 0x4d }, { 10, 26, 0x24 } };
    static const LNTSHADOWLAYER Inactive[] = { { 14, 36, 0x29 }, { 3, 8, 0x14 } };
    PFN_DWM_FLUSH pFlush = (PFN_DWM_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    WNDCLASSW Class = { 0, WhiteProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"WindowShadowWhite" };
    LNTWINDOWSHADOW Saved = { sizeof(Saved) }, Shadow = { sizeof(Shadow) };
    HWND Desktop = GetDesktopWindow(), Back = NULL, Window = NULL, Other = NULL;
    HANDLE SavedOpen = GetPropW(Desktop, DWM_PROP_OPEN_TRANSITION);
    BOOL HaveSaved, HaveWorkArea = FALSE, Set;
    LONG System, Level;
    RECT WorkArea, Limited;

    HaveSaved = SystemParametersInfoW(SPI_GETLNTWINDOWSHADOW, 0, &Saved, 0);
    ok(HaveSaved, "SPI_GETLNTWINDOWSHADOW failed, error %lu\n", GetLastError());
    ZeroMemory(&Shadow, sizeof(Shadow));
    Shadow.cbSize = sizeof(Shadow);
    SystemParametersInfoW(SPI_SETLNTWINDOWSHADOW, 0, &Shadow, 0);
    RemovePropW(Desktop, DWM_PROP_OPEN_TRANSITION);
    RegisterClassW(&Class);
    Back = CreateWindowExW(WS_EX_TOOLWINDOW, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0,
                           GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, Class.hInstance,
                           NULL);
    Window = CreateWindowExW(0, Class.lpszClassName, L"Shadow", WS_OVERLAPPEDWINDOW | WS_VISIBLE, SHADOW_LEFT,
                             SHADOW_TOP, SHADOW_WIDTH, SHADOW_HEIGHT, NULL, NULL, Class.hInstance, NULL);
    /* Takes the activation away from the window without covering what the checks read */
    Other = CreateWindowExW(WS_EX_TOOLWINDOW, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 600, 420, 40, 40, NULL,
                            NULL, Class.hInstance, NULL);
    ok(Back && Window && Other, "The test windows could not be created\n");
    if (!Back || !Window || !Other)
        goto Done;
    SetForegroundWindow(Window);
    UpdateWindow(Back);
    UpdateWindow(Window);
    System = ScreenLevel(SHADOW_LEFT + SHADOW_WIDTH / 2, SHADOW_TOP + SHADOW_HEIGHT + 4, pFlush);
    Level = ScreenLevel(SHADOW_LEFT + SHADOW_WIDTH / 2, SHADOW_TOP + SHADOW_HEIGHT + 12, pFlush);
    ok(Level >= 0 && Level < 255, "The system shadow 12 px below the window is %ld\n", Level);

    CopyMemory(Shadow.Active, Active, sizeof(Active));
    CopyMemory(Shadow.Inactive, Inactive, sizeof(Inactive));
    ok(SystemParametersInfoW(SPI_SETLNTWINDOWSHADOW, 0, &Shadow, 0), "SPI_SETLNTWINDOWSHADOW failed, error %lu\n",
       GetLastError());
    CheckShadow(Active, "active", pFlush);
    SetForegroundWindow(Other);
    CheckShadow(Inactive, "inactive", pFlush);
    SetForegroundWindow(Window);

    Shadow.Active[0].uBlur = LNT_SHADOW_BLUR_MAX + 1;
    SetLastError(0xdeadbeef);
    ok(!SystemParametersInfoW(SPI_SETLNTWINDOWSHADOW, 0, &Shadow, 0) && GetLastError() == ERROR_INVALID_PARAMETER,
       "A blur over %u px was accepted, error %lu\n", LNT_SHADOW_BLUR_MAX, GetLastError());
    Shadow.Active[0].uBlur = 90;
    Shadow.cbSize = sizeof(Shadow) - 1;
    SetLastError(0xdeadbeef);
    ok(!SystemParametersInfoW(SPI_SETLNTWINDOWSHADOW, 0, &Shadow, 0) && GetLastError() == ERROR_INVALID_PARAMETER,
       "A short structure was accepted, error %lu\n", GetLastError());
    CheckShadow(Active, "active shadow after rejected updates", pFlush);

    ZeroMemory(&Shadow, sizeof(Shadow));
    Shadow.cbSize = sizeof(Shadow);
    ok(SystemParametersInfoW(SPI_SETLNTWINDOWSHADOW, 0, &Shadow, 0), "Clearing the shadow failed, error %lu\n",
       GetLastError());
    ok(ScreenLevel(SHADOW_LEFT + SHADOW_WIDTH / 2, SHADOW_TOP + SHADOW_HEIGHT + 4, pFlush) == System &&
           ScreenLevel(SHADOW_LEFT + SHADOW_WIDTH / 2, SHADOW_TOP + SHADOW_HEIGHT + 60, pFlush) == 255,
       "Without a theme shadow the system shadow is not back: %ld under the window instead of %ld, %ld 60 px below\n",
       ScreenLevel(SHADOW_LEFT + SHADOW_WIDTH / 2, SHADOW_TOP + SHADOW_HEIGHT + 4, pFlush), System,
       ScreenLevel(SHADOW_LEFT + SHADOW_WIDTH / 2, SHADOW_TOP + SHADOW_HEIGHT + 60, pFlush));

    /* A theme can ask for no shadow at all, which is not the same as having none of its own */
    Shadow.bNone = TRUE;
    ok(SystemParametersInfoW(SPI_SETLNTWINDOWSHADOW, 0, &Shadow, 0), "Turning the shadow off failed, error %lu\n",
       GetLastError());
    CheckShadow(Shadow.Active, "absent active", pFlush);
    SetForegroundWindow(Other);
    CheckShadow(Shadow.Inactive, "absent inactive", pFlush);
    SetForegroundWindow(Window);
    Shadow.Active[0].uAlpha = 1;
    SetLastError(0xdeadbeef);
    ok(!SystemParametersInfoW(SPI_SETLNTWINDOWSHADOW, 0, &Shadow, 0) && GetLastError() == ERROR_INVALID_PARAMETER,
       "A shadow that is both off and drawn was accepted, error %lu\n", GetLastError());
    ZeroMemory(&Shadow, sizeof(Shadow));
    Shadow.cbSize = sizeof(Shadow);
    ok(SystemParametersInfoW(SPI_SETLNTWINDOWSHADOW, 0, &Shadow, 0), "Turning the shadow on again failed, error %lu\n",
       GetLastError());
    Level = ScreenLevel(SHADOW_LEFT + SHADOW_WIDTH / 2, SHADOW_TOP + SHADOW_HEIGHT + 4, pFlush);
    ok(Level == System, "After a theme without a shadow the system shadow is %ld instead of %ld\n", Level, System);

    /* A theme's shadow falls under an appbar, which can be transparent, and the system shadow ends at it */
    HaveWorkArea = SystemParametersInfoW(SPI_GETWORKAREA, 0, &WorkArea, 0);
    ok(HaveWorkArea, "SPI_GETWORKAREA failed, error %lu\n", GetLastError());
    if (!HaveWorkArea)
        goto Done;
    Limited = WorkArea;
    Limited.bottom = SHADOW_TOP + SHADOW_HEIGHT + 8;
    Set = SystemParametersInfoW(SPI_SETWORKAREA, 0, &Limited, 0);
    ok(Set, "SPI_SETWORKAREA failed, error %lu\n", GetLastError());
    if (!Set)
        goto Done;
    CopyMemory(Shadow.Active, Active, sizeof(Active));
    CopyMemory(Shadow.Inactive, Inactive, sizeof(Inactive));
    Set = SystemParametersInfoW(SPI_SETLNTWINDOWSHADOW, 0, &Shadow, 0);
    ok(Set, "Setting the shadow over an appbar failed, error %lu\n", GetLastError());
    if (!Set)
        goto Done;
    CheckShadow(Active, "active, over an appbar,", pFlush);
    ZeroMemory(&Shadow, sizeof(Shadow));
    Shadow.cbSize = sizeof(Shadow);
    Set = SystemParametersInfoW(SPI_SETLNTWINDOWSHADOW, 0, &Shadow, 0);
    ok(Set, "Clearing the shadow over an appbar failed, error %lu\n", GetLastError());
    if (!Set)
        goto Done;
    Level = ScreenLevel(SHADOW_LEFT + SHADOW_WIDTH / 2, SHADOW_TOP + SHADOW_HEIGHT + 4, pFlush);
    ok(Level == System, "The system shadow over an appbar is %ld under the window instead of %ld\n", Level, System);
    Level = ScreenLevel(SHADOW_LEFT + SHADOW_WIDTH / 2, SHADOW_TOP + SHADOW_HEIGHT + 12, pFlush);
    ok(Level == 255, "The system shadow is %ld below the work area instead of 255\n", Level);

Done:
    if (HaveWorkArea)
        ok(SystemParametersInfoW(SPI_SETWORKAREA, 0, &WorkArea, 0), "The work area was not put back, error %lu\n",
           GetLastError());
    if (Other)
        DestroyWindow(Other);
    if (Window)
        DestroyWindow(Window);
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    if (SavedOpen)
        SetPropW(Desktop, DWM_PROP_OPEN_TRANSITION, SavedOpen);
    if (HaveSaved)
        SystemParametersInfoW(SPI_SETLNTWINDOWSHADOW, 0, &Saved, 0);
}
