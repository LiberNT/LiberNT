/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a window's material without theme glass shows through the colours the window paints for it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>
#include "../../../../base/system/dwm/settings.h"
#include "../../../../base/system/dwm/material.h"

typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(VOID);
typedef HRESULT (WINAPI *PFN_DWM_IS_COMPOSITION_ENABLED)(BOOL *);

#define KEY_BACK  RGB(90, 140, 190)
#define KEY_LEFT  200
#define KEY_TOP   200
#define KEY_SIZE  160
#define KEY_SHADE 20

typedef struct _KEY_CASE
{
    PCSTR Name;
    COLORREF Key;
    COLORREF Colorization;
    COLORREF Ink;
    ULONG Opacity;
} KEY_CASE;

static const KEY_CASE KeyCases[] =
{
    { "dark", RGB(28, 32, 40), RGB(39, 43, 51), RGB(255, 255, 255), 0 },
    { "light", RGB(238, 238, 238), RGB(243, 243, 243), RGB(0, 0, 0), 0 },
    { "light, 73% opaque", RGB(238, 238, 238), RGB(243, 243, 243), RGB(0, 0, 0), 187 },
};

static const KEY_CASE *g_KeyCase;

static VOID
KeyFill(HDC Dc, INT Left, INT Top, INT Right, INT Bottom, COLORREF Color)
{
    RECT Rect = { Left, Top, Right, Bottom };
    HBRUSH Brush = CreateSolidBrush(Color);

    FillRect(Dc, &Rect, Brush);
    DeleteObject(Brush);
}

static COLORREF
KeyShade(COLORREF Color)
{
    return RGB(GetRValue(Color) - KEY_SHADE, GetGValue(Color) - KEY_SHADE, GetBValue(Color) - KEY_SHADE);
}

static LRESULT CALLBACK
KeyWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);

        if (GetWindowLongPtrW(Window, GWLP_USERDATA))
        {
            KeyFill(Dc, 0, 0, KEY_SIZE, KEY_SIZE, g_KeyCase->Key);
            KeyFill(Dc, 0, 40, KEY_SIZE, 80, g_KeyCase->Colorization);
            KeyFill(Dc, 0, 80, KEY_SIZE, 120, KeyShade(g_KeyCase->Key));
            KeyFill(Dc, 60, 10, 100, 30, g_KeyCase->Ink);
        }
        else
        {
            KeyFill(Dc, 0, 0, 440, 440, KEY_BACK);
        }
        EndPaint(Window, &Paint);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static INT
KeyChannel(COLORREF Painted, ULONG Glass, ULONG Bit)
{
    INT Key = (g_KeyCase->Key >> Bit) & 0xFF, Paint = (Painted >> Bit) & 0xFF, Through = (Glass >> (16 - Bit)) & 0xFF;

    return Paint + (Through - Key) * (INT)(255 - g_KeyCase->Opacity) / 255;
}

static ULONG
KeyGlass(VOID)
{
    INT Red = GetRValue(KEY_BACK), Green = GetGValue(KEY_BACK), Blue = GetBValue(KEY_BACK);
    INT Luma = (Red * 77 + Green * 151 + Blue * 28) >> 8;

    Red = Luma + (Red - Luma) * (100 + DWM_MATERIAL_SATURATION) / 100;
    Green = Luma + (Green - Luma) * (100 + DWM_MATERIAL_SATURATION) / 100;
    Blue = Luma + (Blue - Luma) * (100 + DWM_MATERIAL_SATURATION) / 100;
    return DwmMaterialGlassPixel((ULONG)Red << 16 | (ULONG)Green << 8 | (ULONG)Blue,
                                 (ULONG)GetRValue(g_KeyCase->Key) << 16 | (ULONG)GetGValue(g_KeyCase->Key) << 8 |
                                     GetBValue(g_KeyCase->Key),
                                 (ULONG)GetRValue(g_KeyCase->Colorization) << 16 |
                                     (ULONG)GetGValue(g_KeyCase->Colorization) << 8 |
                                     GetBValue(g_KeyCase->Colorization));
}

static VOID
KeyCheck(HDC Screen, INT Y, COLORREF Painted, PCSTR Where)
{
    COLORREF Seen = GetPixel(Screen, KEY_LEFT + 30, KEY_TOP + Y);
    ULONG Glass = KeyGlass();
    INT Red = KeyChannel(Painted, Glass, 0), Green = KeyChannel(Painted, Glass, 8), Blue = KeyChannel(Painted, Glass, 16);

    ok(abs(GetRValue(Seen) - Red) <= 3 && abs(GetGValue(Seen) - Green) <= 3 && abs(GetBValue(Seen) - Blue) <= 3,
       "The %s material shows %u, %u, %u where the window painted %s instead of %d, %d, %d\n", g_KeyCase->Name,
       GetRValue(Seen), GetGValue(Seen), GetBValue(Seen), Where, Red, Green, Blue);
}

static VOID
KeyCheckEdge(HDC Screen)
{
    static const float Edges[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    COLORREF Edge = GetPixel(Screen, KEY_LEFT + 30, KEY_TOP);
    COLORREF Inside = GetPixel(Screen, KEY_LEFT + 30, KEY_TOP + 20);
    INT Light = (INT)DwmMaterialRimLight(30.5f, 0.5f, KEY_SIZE, KEY_SIZE, 0.0f, Edges);
    INT Want = min(GetGValue(Inside) + Light, 255);

    ok(Light > 8, "The edge light is only %d\n", Light);
    ok(abs(GetGValue(Edge) - Want) <= 3, "The edge of the %s material is %u instead of %d, its inside %u lit by %d\n",
       g_KeyCase->Name, GetGValue(Edge), Want, GetGValue(Inside), Light);
}

static HWND
KeyCreateWindow(INT X, INT Y, INT Size, BOOL Material)
{
    HWND Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmMaterialKey", L"", WS_POPUP, X, Y, Size, Size,
                                  NULL, NULL, GetModuleHandleW(NULL), NULL);

    if (Window != NULL)
        SetWindowLongPtrW(Window, GWLP_USERDATA, Material);
    return Window;
}

START_TEST(material_key)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    PFN_DWM_FLUSH Flush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    WNDCLASSW Class = { 0 };
    BOOL Enabled = FALSE;
    HWND Back, Window;
    HDC Screen;
    UINT i;

    if (!IsCompositionEnabled || !Flush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    if (FindWindowW(DWM_SETTINGS_CLASS, NULL) == NULL)
    {
        skip("the LiberNT compositor is not running\n");
        return;
    }
    Class.lpfnWndProc = KeyWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmMaterialKey";
    RegisterClassW(&Class);
    Back = KeyCreateWindow(40, 40, 440, FALSE);
    ok(Back != NULL, "Creating the backdrop window failed\n");
    if (Back == NULL)
        goto Cleanup;
    ShowWindow(Back, SW_SHOWNOACTIVATE);
    UpdateWindow(Back);
    for (i = 0; i < _countof(KeyCases); i++)
    {
        g_KeyCase = &KeyCases[i];
        Window = KeyCreateWindow(KEY_LEFT, KEY_TOP, KEY_SIZE, TRUE);
        ok(Window != NULL, "Creating the %s window failed\n", g_KeyCase->Name);
        if (Window == NULL)
            continue;
        ok(SetPropW(Window, DWM_PROP_SYSTEM_BACKDROP_TYPE, (HANDLE)(ULONG_PTR)DWM_BACKDROP_TRANSIENT) &&
               SetPropW(Window, DWM_PROP_BACKDROP_REGION, (HANDLE)(ULONG_PTR)DWM_BACKDROP_REGION_WINDOW) &&
               SetPropW(Window, DWM_PROP_BACKDROP_COLOR, (HANDLE)(ULONG_PTR)(g_KeyCase->Key + 1)) &&
               SetPropW(Window, DWM_PROP_BACKDROP_COLORIZATION, (HANDLE)(ULONG_PTR)(g_KeyCase->Colorization + 1)) &&
               SetPropW(Window, DWM_PROP_BACKDROP_OPACITY, (HANDLE)(ULONG_PTR)(g_KeyCase->Opacity + 1)),
           "The %s props could not be set\n", g_KeyCase->Name);
        ShowWindow(Window, SW_SHOWNOACTIVATE);
        UpdateWindow(Window);
        GdiFlush();
        ok(Flush() == S_OK, "DwmFlush failed\n");

        Screen = GetDC(NULL);
        KeyCheck(Screen, 20, g_KeyCase->Key, "its key");
        KeyCheck(Screen, 60, g_KeyCase->Colorization, "its colorization");
        KeyCheck(Screen, 100, KeyShade(g_KeyCase->Key), "a shade darker than its key");
        ok(GetPixel(Screen, KEY_LEFT + 80, KEY_TOP + 20) == g_KeyCase->Ink,
           "Ink on the %s material shows 0x%06lx instead of 0x%06lx\n", g_KeyCase->Name,
           GetPixel(Screen, KEY_LEFT + 80, KEY_TOP + 20), g_KeyCase->Ink);
        KeyCheckEdge(Screen);
        ReleaseDC(NULL, Screen);
        DestroyWindow(Window);
    }
    DestroyWindow(Back);

Cleanup:
    UnregisterClassW(L"DwmMaterialKey", GetModuleHandleW(NULL));
}
