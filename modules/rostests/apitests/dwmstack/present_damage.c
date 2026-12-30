/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a frame with dirty rectangles draws only those again, and blurs a glass frame again only when it shows them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dwmapi.h>

#include <libernt/dwmframe.h>
#include "frame_work.h"

#define PRESENTS     8
#define WIDTH        800
#define HEIGHT       440
#define BACK_X       100
#define BACK_Y       60
#define GLASS_X      200
#define GLASS_Y      60
#define GLASS_WIDTH  400
#define GLASS_HEIGHT 300
#define MARGIN       32
#define READ_WIDTH   (GLASS_WIDTH + 2 * MARGIN)
#define READ_HEIGHT  (GLASS_HEIGHT + 2 * MARGIN)

typedef struct _DAMAGE_CASE
{
    PCSTR Name;
    ULONG Count;
    RECT Rects[2];
    BOOL Blurred;
    ULONG Most;
} DAMAGE_CASE;

static const DAMAGE_CASE Cases[] =
{
    {"beside the glass", 1, {{20, 20, 36, 36}}, FALSE, WIDTH * HEIGHT / 32},
    {"on both sides of the glass", 2, {{20, 20, 36, 36}, {740, 400, 756, 416}}, FALSE, WIDTH * HEIGHT / 32},
    {"below the content", 1, {{400, 300, 416, 316}}, FALSE, WIDTH * HEIGHT / 32},
    {"below the caption", 1, {{400, 68, 416, 84}}, TRUE, GLASS_WIDTH * GLASS_HEIGHT},
    {"below the left side of the frame", 1, {{200, 200, 204, 216}}, TRUE, GLASS_WIDTH * GLASS_HEIGHT / 2},
};

static PROFILE_START ProfileStart;
static PROFILE_STOP ProfileStop;
static ID3D11Device *Device;
static ID3D11DeviceContext *Context;
static IDXGISwapChain1 *Chain;
static DWORD Pixels[WIDTH * HEIGHT];

static VOID
Present(const RECT *Rects, ULONG Count, DWORD Color)
{
    DXGI_PRESENT_PARAMETERS Parameters = {Count, (RECT *)Rects, NULL, NULL};
    const RECT Whole = {0, 0, WIDTH, HEIGHT};
    ID3D11Texture2D *Buffer = NULL;
    ULONG Index;

    ok_hr(IDXGISwapChain1_GetBuffer(Chain, 0, &IID_ID3D11Texture2D, (void **)&Buffer), S_OK);
    if (Buffer == NULL)
        return;
    for (Index = 0; Index < ARRAYSIZE(Pixels); ++Index)
        Pixels[Index] = Color;
    for (Index = 0; Index < max(Count, 1); ++Index)
    {
        const RECT *Rect = Count != 0 ? &Rects[Index] : &Whole;
        D3D11_BOX Box = {Rect->left, Rect->top, 0, Rect->right, Rect->bottom, 1};

        ID3D11DeviceContext_UpdateSubresource(Context, (ID3D11Resource *)Buffer, 0, &Box, Pixels, WIDTH * sizeof(DWORD), 0);
    }
    ID3D11Texture2D_Release(Buffer);
    ok_hr(IDXGISwapChain1_Present1(Chain, 0, 0, &Parameters), S_OK);
}

static VOID
Measure(const DAMAGE_CASE *Case)
{
    static DPT_SNAPSHOT Snapshot;
    const DPT_DOMAIN *Dwm = &Snapshot.Domain[0];
    ULONGLONG Drawn = MAXULONGLONG, Filtered = MAXULONGLONG, Shaded = MAXULONGLONG;
    ULONG Session = 0, Step;

    for (Step = 0; Step < PRESENTS; ++Step)
    {
        ok_hr(ProfileStart(&Session), S_OK);
        Present(Case->Rects, Case->Count, (Step & 1) ? 0xfffafafa : 0xff0a0a0a);
        ok_hr(DwmFlush(), S_OK);
        ok_hr(ProfileStop(Session, &Snapshot, sizeof(Snapshot)), S_OK);
        ok(Snapshot.Available & 1, "The compositor returned no counters\n");
        ok(Dwm->Counter[DPT_BEGIN].Bytes != 0, "%s: the compositor drew nothing for frame %lu\n", Case->Name, Step);
        Drawn = min(Drawn, Dwm->Counter[DPT_BEGIN].Bytes / sizeof(ULONG));
        Filtered = min(Filtered, Dwm->Counter[DPT_BLUR_FILTER].Entered);
        Shaded = min(Shaded, Dwm->Counter[DPT_SHARED_COMPOSE].Bytes / sizeof(ULONG));
    }
    trace("%s: at least %I64u pixels drawn, %I64u shaded and %I64u blurs filtered for a frame\n", Case->Name, Drawn,
          Shaded, Filtered);
    /* Other windows can only add to a frame, so the least of them is the frame alone. */
    if (Case->Blurred)
    {
        ok(Filtered != 0, "%s: the glass was not blurred again\n", Case->Name);
        ok(Shaded < GLASS_WIDTH * GLASS_HEIGHT, "%s: every frame shaded at least %I64u pixels, more than the window has\n",
           Case->Name, Shaded);
    }
    ok(Drawn < Case->Most, "%s: every frame drew at least %I64u pixels again\n", Case->Name, Drawn);
    ok(Case->Blurred || Filtered == 0, "%s: every frame filtered at least %I64u blurs again\n", Case->Name, Filtered);
}

static BOOL
ReadGlass(DWORD *Picture)
{
    BITMAPINFO Info = {{sizeof(Info.bmiHeader), READ_WIDTH, -READ_HEIGHT, 1, 32, BI_RGB}};
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    PVOID Bits = NULL;
    HBITMAP Bitmap = CreateDIBSection(Screen, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    BOOL Read = FALSE;

    if (Bitmap != NULL && Memory != NULL)
    {
        HGDIOBJ Old = SelectObject(Memory, Bitmap);

        Read = BitBlt(Memory, 0, 0, READ_WIDTH, READ_HEIGHT, Screen, BACK_X + GLASS_X - MARGIN, BACK_Y + GLASS_Y - MARGIN,
                      SRCCOPY);
        GdiFlush();
        memcpy(Picture, Bits, READ_WIDTH * READ_HEIGHT * sizeof(DWORD));
        SelectObject(Memory, Old);
    }
    if (Bitmap != NULL)
        DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    return Read;
}

static VOID
CompareKeptBlur(HWND Glass, HWND Lower, const RECT *Below)
{
    static DWORD Kept[READ_WIDTH * READ_HEIGHT], Fresh[READ_WIDTH * READ_HEIGHT];
    ULONG Index, Different = 0;

    Present(NULL, 0, 0xffffffff);
    ok_hr(DwmFlush(), S_OK);
    Present(Below, 1, 0xff000000);
    ok_hr(DwmFlush(), S_OK);
    ok(ReadGlass(Kept), "The glass was not read\n");
    ShowWindow(Glass, SW_HIDE);
    if (Lower != NULL)
        ShowWindow(Lower, SW_HIDE);
    ok_hr(DwmFlush(), S_OK);
    if (Lower != NULL)
    {
        ShowWindow(Lower, SW_SHOWNA);
        UpdateWindow(Lower);
    }
    ShowWindow(Glass, SW_SHOWNA);
    UpdateWindow(Glass);
    ok_hr(DwmFlush(), S_OK);
    ok(ReadGlass(Fresh), "The glass was not read\n");
    for (Index = 0; Index < ARRAYSIZE(Kept); ++Index)
        Different += (Kept[Index] & 0xffffff) != (Fresh[Index] & 0xffffff);
    ok(Different == 0, "A change at %ld,%ld %ld,%ld left %lu wrong pixels in %s\n", Below->left, Below->top,
       Below->right, Below->bottom, Different, Lower != NULL ? "the stacked glass" : "the glass");
}

static VOID
CompareAround(HWND Glass, HWND Lower)
{
    LONG X, Y;

    for (Y = GLASS_Y - 24; Y < GLASS_Y + GLASS_HEIGHT + 24; Y += 58)
    {
        for (X = GLASS_X - 24; X < GLASS_X + GLASS_WIDTH + 24; X += 53)
        {
            const RECT Below = {X, Y, X + 16, Y + 16};

            CompareKeptBlur(Glass, Lower, &Below);
        }
    }
}

static VOID
TestKeptBlur(HWND Glass)
{
    RECT Content;
    LONG Inset;

    ok(GetClientRect(Glass, &Content), "GetClientRect failed, error %lu\n", GetLastError());
    MapWindowPoints(Glass, NULL, (POINT *)&Content, 2);
    OffsetRect(&Content, -BACK_X, -BACK_Y);
    /* Hiding the window deactivates it, which changes its caption once. */
    ShowWindow(Glass, SW_HIDE);
    ShowWindow(Glass, SW_SHOWNA);
    UpdateWindow(Glass);
    for (Inset = 0; Inset < 120; Inset += 6)
    {
        RECT Below = Content;

        InflateRect(&Below, -Inset, -Inset);
        CompareKeptBlur(Glass, NULL, &Below);
    }
    CompareAround(Glass, NULL);
}

static VOID
TestStackedBlur(HWND Glass, PCWSTR Class)
{
    static const POINT Offsets[] = {{-14, -14}, {14, 14}};
    BOOL Off = TRUE;
    ULONG Index, Edge;
    LONG Distance;
    HWND Lower;

    Lower = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, Class, L"lower", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                            BACK_X + GLASS_X, BACK_Y + GLASS_Y, GLASS_WIDTH, GLASS_HEIGHT, NULL, NULL,
                            GetModuleHandleW(NULL), NULL);
    ok(Lower != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Lower == NULL)
        return;
    DwmSetWindowAttribute(Lower, DWMWA_TRANSITIONS_FORCEDISABLED, &Off, sizeof(Off));
    for (Index = 0; Index < ARRAYSIZE(Offsets); ++Index)
    {
        ok(SetWindowPos(Lower, Glass, BACK_X + GLASS_X + Offsets[Index].x, BACK_Y + GLASS_Y + Offsets[Index].y, 0, 0,
                        SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW), "SetWindowPos failed, error %lu\n", GetLastError());
        ok(GetWindow(Glass, GW_HWNDNEXT) == Lower, "The lower glass is not right below the upper one\n");
        UpdateWindow(Lower);
        for (Distance = 0; Distance < 60; Distance += 10)
        {
            const RECT Edges[] =
            {
                {0, 0, GLASS_X - Distance, HEIGHT},
                {0, 0, WIDTH, GLASS_Y - Distance},
                {GLASS_X + Distance, GLASS_Y + Distance, GLASS_X + GLASS_WIDTH - Distance, GLASS_Y + GLASS_HEIGHT - Distance},
            };

            for (Edge = 0; Edge < ARRAYSIZE(Edges); ++Edge)
                if (!IsRectEmpty(&Edges[Edge]))
                    CompareKeptBlur(Glass, Lower, &Edges[Edge]);
        }
    }
    CompareAround(Glass, Lower);
    DestroyWindow(Lower);
}

/* The frame GDI draws over becomes part of the window picture for a while, then frames are a layer again */
static VOID
TestDrawnOver(HWND Back)
{
    const RECT Drawn = {40, 380, 80, 420};
    HDC Window = GetDC(Back), Screen = GetDC(NULL);
    ULONG Step, Earlier;
    COLORREF Color;

    Present(NULL, 0, 0xffffffff);
    ok_hr(DwmFlush(), S_OK);
    FillRect(Window, &Drawn, GetStockObject(BLACK_BRUSH));
    GdiFlush();
    ok_hr(DwmFlush(), S_OK);
    Color = GetPixel(Screen, BACK_X + 60, BACK_Y + 400);
    ok(Color == RGB(0, 0, 0), "The screen shows 0x%06lx instead of the drawing over the frame\n", Color);
    for (Step = 0; Step < 2 * DWM_DX_DIRECT_PRESENTS; ++Step)
    {
        const RECT Part = {Step * 40, 10, Step * 40 + 20, 30};

        Present(&Part, 1, 0xff808080);
        ok_hr(DwmFlush(), S_OK);
        Color = GetPixel(Screen, BACK_X + 60, BACK_Y + 400);
        ok(Color == RGB(255, 255, 255), "Frame %lu leaves 0x%06lx of the drawing on the screen\n", Step, Color);
        for (Earlier = 0; Earlier <= Step; ++Earlier)
        {
            Color = GetPixel(Screen, BACK_X + Earlier * 40 + 10, BACK_Y + 20);
            ok(Color == RGB(128, 128, 128), "Frame %lu shows 0x%06lx where frame %lu changed\n", Step, Color, Earlier);
        }
    }
    ReleaseDC(NULL, Screen);
    ReleaseDC(Back, Window);
}

START_TEST(present_damage)
{
    HMODULE Profiler = LoadLibraryW(L"dwmprof.dll");
    DXGI_SWAP_CHAIN_DESC1 Desc = {WIDTH, HEIGHT, DXGI_FORMAT_B8G8R8A8_UNORM};
    IDXGIFactory2 *Factory = NULL;
    WNDCLASSW Class = {0, DefWindowProcW, 0, 0, GetModuleHandleW(NULL)};
    BOOL Enabled = FALSE, Off = TRUE;
    HWND Back, Glass;
    ULONG Index;
    HRESULT hr;

    ProfileStart = Profiler ? (PROFILE_START)GetProcAddress(Profiler, "DwmProfileStartCapture") : NULL;
    ProfileStop = Profiler ? (PROFILE_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture") : NULL;
    if (!ProfileStart || !ProfileStop || FAILED(DwmIsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("The compositor or its profiler is not available\n");
        return;
    }
    if (!SoftwareCompositor())
    {
        skip("Another compositor can publish a frame after the flush\n");
        return;
    }
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"PresentDamageGlass";
    ok(RegisterClassW(&Class), "RegisterClassW failed, error %lu\n", GetLastError());
    Back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", NULL, WS_POPUP | WS_VISIBLE,
                           BACK_X, BACK_Y, WIDTH, HEIGHT, NULL, NULL, GetModuleHandleW(NULL), NULL);
    Glass = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"glass", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                            BACK_X + GLASS_X, BACK_Y + GLASS_Y, GLASS_WIDTH, GLASS_HEIGHT, NULL, NULL, Class.hInstance,
                            NULL);
    ok(Back != NULL && Glass != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Back || !Glass)
        goto Done;
    DwmSetWindowAttribute(Glass, DWMWA_TRANSITIONS_FORCEDISABLED, &Off, sizeof(Off));

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Done;
    hr = CreateDXGIFactory1(&IID_IDXGIFactory2, (void **)&Factory);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Done;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 1;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_SEQUENTIAL;
    hr = IDXGIFactory2_CreateSwapChainForHwnd(Factory, (IUnknown *)Device, Back, &Desc, NULL, NULL, &Chain);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Done;
    ShowWindow(Glass, SW_SHOW);
    SetForegroundWindow(Glass);
    UpdateWindow(Glass);
    for (Index = 0; Index < 4; ++Index)
    {
        Present(NULL, 0, 0xff808080);
        ok_hr(DwmFlush(), S_OK);
    }

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
        Measure(&Cases[Index]);
    TestKeptBlur(Glass);
    TestStackedBlur(Glass, Class.lpszClassName);
    TestDrawnOver(Back);

Done:
    if (Chain)
        IDXGISwapChain1_Release(Chain);
    if (Factory)
        IDXGIFactory2_Release(Factory);
    if (Context)
        ID3D11DeviceContext_Release(Context);
    if (Device)
        ID3D11Device_Release(Device);
    if (Glass)
        DestroyWindow(Glass);
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
