/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a translucent card over an adaptive theme glass is laid over the glass as CSS lays it,
 *              when the glass tints toward a colorization other than the key colour the window paints
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>

typedef HRESULT(WINAPI *PFN_DWM_FLUSH)(VOID);

#define ADAPTIVE_BACK RGB(46, 110, 170)

typedef struct _ADAPTIVE_CASE
{
    PCSTR Name;
    COLORREF Key;
    COLORREF Tint;
    BYTE Alpha;
    COLORREF Card;
    BYTE CardAlpha;
} ADAPTIVE_CASE;

static const ADAPTIVE_CASE *g_Case;

static BYTE
Channel(double Value)
{
    return Value <= 0.0 ? 0 : Value >= 255.0 ? 255 : (BYTE)(Value + 0.5);
}

static COLORREF
Mix(COLORREF Under, COLORREF Over, double Alpha)
{
    return RGB(Channel(GetRValue(Over) * Alpha + GetRValue(Under) * (1.0 - Alpha)),
               Channel(GetGValue(Over) * Alpha + GetGValue(Under) * (1.0 - Alpha)),
               Channel(GetBValue(Over) * Alpha + GetBValue(Under) * (1.0 - Alpha)));
}

/* The glass over a flat backdrop: the backdrop saturated by 1.7, under the colorization at the glass opacity */
static COLORREF
GlassExpected(const ADAPTIVE_CASE *Case)
{
    double Red = GetRValue(ADAPTIVE_BACK), Green = GetGValue(ADAPTIVE_BACK), Blue = GetBValue(ADAPTIVE_BACK);
    double Luma = 0.213 * Red + 0.715 * Green + 0.072 * Blue;
    COLORREF Saturated = RGB(Channel(Luma + (Red - Luma) * 1.7), Channel(Luma + (Green - Luma) * 1.7),
                             Channel(Luma + (Blue - Luma) * 1.7));

    return Mix(Saturated, Case->Tint, Case->Alpha / 255.0);
}

static BOOL
Near(COLORREF Got, COLORREF Want, INT Tolerance)
{
    return abs((INT)GetRValue(Got) - GetRValue(Want)) <= Tolerance &&
           abs((INT)GetGValue(Got) - GetGValue(Want)) <= Tolerance &&
           abs((INT)GetBValue(Got) - GetBValue(Want)) <= Tolerance;
}

static LRESULT CALLBACK
AdaptiveProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        COLORREF Color = (COLORREF)GetWindowLongPtrW(Window, GWLP_USERDATA);
        HBRUSH Brush = CreateSolidBrush(Color);
        RECT Card = { 10, 10, 50, 50 };

        FillRect(Dc, &Paint.rcPaint, Brush);
        DeleteObject(Brush);
        if (g_Case && Color == g_Case->Key)
        {
            Brush = CreateSolidBrush(Mix(g_Case->Key, g_Case->Card, g_Case->CardAlpha / 255.0));
            FillRect(Dc, &Card, Brush);
            DeleteObject(Brush);
        }
        EndPaint(Window, &Paint);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND
CreateSquare(INT X, INT Y, INT Size, COLORREF Color)
{
    HWND Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmGlassAdaptive", L"", WS_POPUP, X, Y, Size,
                                  Size, NULL, NULL, GetModuleHandleW(NULL), NULL);

    if (Window)
        SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Color);
    return Window;
}

START_TEST(glass_adaptive)
{
    /* Earzu's notification card: white at .82 on the light glass, a light fill at .065 on the dark one */
    static const ADAPTIVE_CASE Cases[] = {
        { "light", RGB(238, 245, 254), RGB(226, 236, 250), 166, RGB(255, 255, 255), 209 },
        { "dark", RGB(30, 36, 48), RGB(20, 26, 38), 180, RGB(205, 215, 235), 17 },
    };
    PFN_DWM_FLUSH pFlush = (PFN_DWM_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    WNDCLASSW Class = { 0, AdaptiveProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"DwmGlassAdaptive" };
    HWND Back = NULL, Glass = NULL;
    UINT Index;

    ok(pFlush != NULL, "dwmapi misses DwmFlush\n");
    if (!pFlush)
        return;
    RegisterClassW(&Class);
    Back = CreateSquare(40, 40, 440, ADAPTIVE_BACK);
    ok(Back != NULL, "The backdrop window could not be created\n");
    if (!Back)
        goto Done;
    ShowWindow(Back, SW_SHOWNOACTIVATE);
    UpdateWindow(Back);
    for (Index = 0; Index < _countof(Cases); Index++)
    {
        const ADAPTIVE_CASE *Case = &Cases[Index];
        COLORREF Expected = GlassExpected(Case), Pixel, Card;
        HDC Screen;

        g_Case = Case;
        Glass = CreateSquare(200, 200, 120, Case->Key);
        ok(Glass != NULL, "The %s glass window could not be created\n", Case->Name);
        if (!Glass)
            break;
        SetPropW(Glass, DWM_PROP_SYSTEM_BACKDROP_TYPE, (HANDLE)(ULONG_PTR)DWM_BACKDROP_TRANSIENT);
        SetPropW(Glass, DWM_PROP_BACKDROP_REGION, (HANDLE)(ULONG_PTR)DWM_BACKDROP_REGION_WINDOW);
        SetPropW(Glass, DWM_PROP_BACKDROP_COLOR, (HANDLE)(ULONG_PTR)(Case->Key + 1));
        SetPropW(Glass, DWM_PROP_BACKDROP_COLORIZATION, (HANDLE)(ULONG_PTR)(Case->Tint + 1));
        SetPropW(Glass, DWM_PROP_BACKDROP_OPACITY, (HANDLE)(ULONG_PTR)(Case->Alpha + 1));
        SetPropW(Glass, DWM_PROP_BACKDROP_GLASS, (HANDLE)(ULONG_PTR)DWM_BACKDROP_GLASS(40, 170));
        ShowWindow(Glass, SW_SHOWNOACTIVATE);
        UpdateWindow(Glass);
        pFlush();
        Screen = GetDC(NULL);
        Pixel = GetPixel(Screen, 260, 290);
        Card = GetPixel(Screen, 230, 230);
        ReleaseDC(NULL, Screen);
        ok(Near(Pixel, Expected, 1), "The %s adaptive glass is 0x%06lx instead of 0x%06lx\n", Case->Name, Pixel,
           Expected);
        ok(Near(Card, Mix(Expected, Case->Card, Case->CardAlpha / 255.0), 2),
           "The %s card on the adaptive glass is 0x%06lx instead of 0x%06lx\n", Case->Name, Card,
           Mix(Expected, Case->Card, Case->CardAlpha / 255.0));
        DestroyWindow(Glass);
        Glass = NULL;
    }

Done:
    g_Case = NULL;
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
