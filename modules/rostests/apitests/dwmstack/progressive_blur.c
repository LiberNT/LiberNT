/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that DWM draws the spec's progressive blur behind a window that asks for it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <math.h>
#include <stdlib.h>
#include <dwmapi.h>
#include <libernt/dwmframe.h>
#include <libernt/dwmprof.h>

typedef HRESULT(WINAPI *PFN_DWM_FLUSH)(VOID);
typedef HRESULT(WINAPI *PFN_BLUR_BEHIND)(HWND, const DWM_BLURBEHIND *);
typedef HRESULT(WINAPI *PFN_PROFILE_START)(ULONG *);
typedef HRESULT(WINAPI *PFN_PROFILE_STOP)(ULONG, DPT_SNAPSHOT *, ULONG);

#define BAND_LEFT     100
#define BAND_TOP      200
#define BAND_WIDTH    400
#define BAND_HEIGHT   148
#define BAND_STRENGTH 48

/* White, then black from row 60 to row 110 of the band, then white again */
static BYTE
BackdropLevel(LONG Y)
{
    return (Y >= BAND_TOP + 60 && Y < BAND_TOP + 110) ? 0 : 255;
}

static LRESULT CALLBACK
StripeProc(HWND hwnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_ERASEBKGND)
    {
        RECT Rect;

        GetClientRect(hwnd, &Rect);
        FillRect((HDC)wParam, &Rect, (HBRUSH)GetStockObject(WHITE_BRUSH));
        SetRect(&Rect, 0, BAND_TOP + 60, Rect.right, BAND_TOP + 110);
        FillRect((HDC)wParam, &Rect, (HBRUSH)GetStockObject(BLACK_BRUSH));
        return 1;
    }
    return DefWindowProcW(hwnd, Msg, wParam, lParam);
}

static LONG
Reflect(LONG Index, LONG Count)
{
    LONG Period = 2 * Count;

    Index %= Period;
    if (Index < 0)
        Index += Period;
    return Index < Count ? Index : Period - 1 - Index;
}

static double
LayerMask(ULONG Layer, double Fraction)
{
    double Start = Layer / 5.0, Full = (Layer + 1) / 5.0, Hold = min((Layer + 2) / 5.0, 1.0);

    if (Fraction <= Start)
        return 0.0;
    if (Fraction < Full)
        return (Fraction - Start) / (Full - Start);
    if (Fraction <= Hold || Layer >= 3)
        return 1.0;
    return Fraction < Hold + 0.2 ? 1.0 - (Fraction - Hold) / 0.2 : 0.0;
}

/* The spec's five backdrop-filter layers (blur Strength / 2^(4 - t) px, mirrored edges inside the element) under
 * linear-gradient masks, on a backdrop that only varies down the band */
static VOID
ExpectedBand(double Level[BAND_HEIGHT])
{
    double Blurred[BAND_HEIGHT];
    ULONG Layer;
    LONG Row, Tap;

    for (Row = 0; Row < BAND_HEIGHT; Row++)
        Level[Row] = BackdropLevel(BAND_TOP + Row);
    for (Layer = 0; Layer < 5; Layer++)
    {
        double Sigma = BAND_STRENGTH / (double)(1u << (4 - Layer));
        LONG Radius = (LONG)ceil(3.0 * Sigma);

        for (Row = 0; Row < BAND_HEIGHT; Row++)
        {
            double Sum = 0.0, Total = 0.0;

            for (Tap = -Radius; Tap <= Radius; Tap++)
            {
                double Weight = exp(-0.5 * (Tap / Sigma) * (Tap / Sigma));

                Sum += Weight * Level[Reflect(Row + Tap, BAND_HEIGHT)];
                Total += Weight;
            }
            Blurred[Row] = Sum / Total;
        }
        for (Row = 0; Row < BAND_HEIGHT; Row++)
            Level[Row] += (Blurred[Row] - Level[Row]) * LayerMask(Layer, (Row + 0.5) / BAND_HEIGHT);
    }
}

static BOOL
ShowLayer(HWND Window, LONG Left, LONG Top, ULONG Pixel)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), BAND_WIDTH, -BAND_HEIGHT, 1, 32, BI_RGB } };
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    POINT Destination = { Left, Top }, Source = { 0, 0 };
    SIZE Size = { BAND_WIDTH, BAND_HEIGHT };
    PVOID Bits = NULL;
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    HGDIOBJ Old;
    BOOL Ok = FALSE;

    if (Bitmap && Bits)
    {
        ULONG *Pixels = Bits;
        LONG Index;

        for (Index = 0; Index < BAND_WIDTH * BAND_HEIGHT; Index++)
            Pixels[Index] = Pixel;
        Old = SelectObject(Memory, Bitmap);
        Ok = UpdateLayeredWindow(Window, Screen, &Destination, &Size, Memory, &Source, 0, &Blend, ULW_ALPHA);
        SelectObject(Memory, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    return Ok;
}

static BOOL
ShowTransparent(HWND Window)
{
    return ShowLayer(Window, BAND_LEFT, BAND_TOP, 0);
}

/* A layer that changes above the band leaves its backdrop as it was: the band must not filter it again */
static VOID
CheckCoverReusesBand(PFN_DWM_FLUSH pFlush)
{
    HMODULE Profiler = LoadLibraryW(L"dwmprof.dll");
    PFN_PROFILE_START ProfileStart = Profiler ? (PFN_PROFILE_START)GetProcAddress(Profiler, "DwmProfileStartCapture") : NULL;
    PFN_PROFILE_STOP ProfileStop = Profiler ? (PFN_PROFILE_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture") : NULL;
    HWND Cover = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, L"STATIC", L"",
                                 WS_POPUP, BAND_LEFT + 40, BAND_TOP + 20, BAND_WIDTH, BAND_HEIGHT, NULL, NULL, NULL,
                                 NULL);
    static DPT_SNAPSHOT Snapshot;
    ULONG Session = 0, Index;

    ok(Cover != NULL, "The cover could not be created\n");
    if (!Cover)
        return;
    ok(ShowLayer(Cover, BAND_LEFT + 40, BAND_TOP + 20, 0x80400000), "The cover could not be shown\n");
    ShowWindow(Cover, SW_SHOWNOACTIVATE);
    pFlush();
    ok(ProfileStart && ProfileStop && SUCCEEDED(ProfileStart(&Session)), "The compositor profile could not be started\n");
    for (Index = 1; Index <= 8; Index++)
    {
        ShowLayer(Cover, BAND_LEFT + 40, BAND_TOP + 20, 0x80000000 | (Index * 0x1F) << 8);
        pFlush();
    }
    if (Session && ProfileStop && SUCCEEDED(ProfileStop(Session, &Snapshot, sizeof(Snapshot))) && (Snapshot.Available & 1))
    {
        ok(Snapshot.Domain[0].Counter[DPT_FRAME].Entered >= 8, "Only %I64u frames composed the 8 cover changes\n",
           Snapshot.Domain[0].Counter[DPT_FRAME].Entered);
        ok(Snapshot.Domain[0].Counter[DPT_BLUR_FILTER].Bytes < (ULONGLONG)BAND_WIDTH * BAND_HEIGHT * 4,
           "The unchanged band was filtered again: %I64u filter passes, %I64u bytes, the band is %u bytes\n",
           Snapshot.Domain[0].Counter[DPT_BLUR_FILTER].Entered, Snapshot.Domain[0].Counter[DPT_BLUR_FILTER].Bytes,
           BAND_WIDTH * BAND_HEIGHT * 4);
    }
    else
        ok(0, "The compositor profile could not be read\n");
    DestroyWindow(Cover);
}

START_TEST(progressive_blur)
{
    static const LONG Rows[] = { 0, 20, 40, 48, 56, 64, 72, 88, 96, 104, 112, 120, 128, 136, 144, 147 };
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_FLUSH pFlush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    PFN_BLUR_BEHIND pBlurBehind = DwmApi ? (PFN_BLUR_BEHIND)GetProcAddress(DwmApi, "DwmEnableBlurBehindWindow") : NULL;
    WNDCLASSW Class = { 0, StripeProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"ProgressiveBlurBack" };
    DWM_BLURBEHIND BlurBehind = { DWM_BB_ENABLE | DWM_BB_BLURREGION, TRUE, NULL, FALSE };
    HWND Desktop = GetDesktopWindow(), Back = NULL, Band = NULL;
    HANDLE SavedOpen = GetPropW(Desktop, DWM_PROP_OPEN_TRANSITION);
    double Expected[BAND_HEIGHT];
    UINT Index;
    HDC Dc;

    ok(pFlush && pBlurBehind, "dwmapi misses DwmFlush or DwmEnableBlurBehindWindow\n");
    if (!pFlush || !pBlurBehind)
        return;
    RemovePropW(Desktop, DWM_PROP_OPEN_TRANSITION);
    RegisterClassW(&Class);
    Back = CreateWindowExW(WS_EX_TOOLWINDOW, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0,
                           GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, Class.hInstance,
                           NULL);
    Band = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, BAND_LEFT,
                           BAND_TOP, BAND_WIDTH, BAND_HEIGHT, NULL, NULL, NULL, NULL);
    ok(Back && Band, "The test windows could not be created\n");
    if (!Back || !Band)
        goto Done;
    UpdateWindow(Back);
    ok(ShowTransparent(Band), "The transparent band could not be shown, error %lu\n", GetLastError());
    ok(pBlurBehind(Band, &BlurBehind) == S_OK, "Blur behind the band could not be enabled\n");
    ok(SetPropW(Band, DWM_PROP_BACKGROUND_EFFECT,
                (HANDLE)(ULONG_PTR)DWM_BACKGROUND_EFFECT_PROGRESSIVE(DWM_PROGRESSIVE_BOTTOM, BAND_STRENGTH)),
       "The progressive blur could not be requested\n");
    ShowWindow(Band, SW_SHOWNOACTIVATE);
    pFlush();

    ExpectedBand(Expected);
    Dc = GetDC(NULL);
    for (Index = 0; Index < _countof(Rows); Index++)
    {
        LONG Want = (LONG)floor(Expected[Rows[Index]] + 0.5);
        LONG Level = (LONG)GetGValue(GetPixel(Dc, BAND_LEFT + BAND_WIDTH / 2, BAND_TOP + Rows[Index]));

        ok(labs(Level - Want) <= 5, "Row %ld of the band is %ld instead of %ld (backdrop %u)\n", Rows[Index], Level,
           Want, BackdropLevel(BAND_TOP + Rows[Index]));
    }
    ok(GetGValue(GetPixel(Dc, BAND_LEFT + BAND_WIDTH / 2, BAND_TOP - 1)) == 255 &&
           GetGValue(GetPixel(Dc, BAND_LEFT - 1, BAND_TOP + 90)) == 0,
       "The blur reaches outside the band: %u above it, %u to its left\n",
       GetGValue(GetPixel(Dc, BAND_LEFT + BAND_WIDTH / 2, BAND_TOP - 1)),
       GetGValue(GetPixel(Dc, BAND_LEFT - 1, BAND_TOP + 90)));
    ReleaseDC(NULL, Dc);
    CheckCoverReusesBand(pFlush);

    RemovePropW(Band, DWM_PROP_BACKGROUND_EFFECT);
    BlurBehind.fEnable = FALSE;
    ok(pBlurBehind(Band, &BlurBehind) == S_OK, "Blur behind the band could not be disabled\n");
    pFlush();
    Dc = GetDC(NULL);
    ok(GetGValue(GetPixel(Dc, BAND_LEFT + BAND_WIDTH / 2, BAND_TOP + 144)) == 255,
       "Without the request the band still blurs: %u at row 144\n",
       GetGValue(GetPixel(Dc, BAND_LEFT + BAND_WIDTH / 2, BAND_TOP + 144)));
    ReleaseDC(NULL, Dc);

Done:
    if (Band)
        DestroyWindow(Band);
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    if (SavedOpen)
        SetPropW(Desktop, DWM_PROP_OPEN_TRANSITION, SavedOpen);
}
