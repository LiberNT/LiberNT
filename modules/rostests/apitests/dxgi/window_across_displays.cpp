/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test a window that lies on two displays
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dwmapi.h>

#define WIDTH  320
#define HEIGHT 200

typedef HRESULT (WINAPI *PFN_FLUSH)(void);
typedef HRESULT (WINAPI *PFN_SET_ATTRIBUTE)(HWND, DWORD, const void *, DWORD);

enum KIND { KindGdi, KindLayered, KindBlt, KindFlip, KindFlipDiscard, KindCount };

static const char *const Names[KindCount] = { "GDI window", "layered window", "blt chain", "flip chain", "flip discard chain" };
static PFN_FLUSH Flush;
static PFN_SET_ATTRIBUTE SetAttribute;
static ID3D11Device *Device;
static ID3D11DeviceContext *Context;
static IDXGIFactory2 *Factory;
static IDXGISwapChain1 *Chain;
static HWND Window;
static HDC Screen, Copy;
static DWORD Pixels[WIDTH * HEIGHT], *Shown;
static RECT First, Second;

static BOOL CALLBACK FindMonitor(HMONITOR Monitor, HDC, LPRECT, LPARAM)
{
    MONITORINFO Info = { sizeof(Info) };

    GetMonitorInfoW(Monitor, &Info);
    if (Info.dwFlags & MONITORINFOF_PRIMARY)
        First = Info.rcMonitor;
    else if (IsRectEmpty(&Second))
        Second = Info.rcMonitor;
    return TRUE;
}

static void Fill(const RECT *Area, UINT Seed)
{
    for (LONG y = Area->top; y < Area->bottom; ++y)
    {
        for (LONG x = Area->left; x < Area->right; ++x)
            Pixels[y * WIDTH + x] = 0xff000000 | (((x * 3 + Seed) & 0xff) << 16) | (((y * 5 + Seed) & 0xff) << 8) | ((x ^ y ^ Seed) & 0xff);
    }
}

static void Paint(HDC Dc, const RECT *Area)
{
    const BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB } };

    IntersectClipRect(Dc, Area->left, Area->top, Area->right, Area->bottom);
    SetDIBitsToDevice(Dc, 0, 0, WIDTH, HEIGHT, 0, 0, 0, HEIGHT, Pixels, &Info, DIB_RGB_COLORS);
}

static LRESULT CALLBACK WindowProc(HWND Handle, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_ERASEBKGND)
        return 1;
    if (Message == WM_PAINT)
    {
        const RECT Whole = { 0, 0, WIDTH, HEIGHT };
        PAINTSTRUCT PaintInfo;
        HDC Dc = BeginPaint(Handle, &PaintInfo);

        if (!Chain)
            Paint(Dc, &Whole);
        EndPaint(Handle, &PaintInfo);
        return 0;
    }
    return DefWindowProcW(Handle, Message, WParam, LParam);
}

static void Settle(void)
{
    MSG Message;

    GdiFlush();
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    for (int Index = 0; Index < 3; ++Index)
        Flush();
}

static void Update(KIND Kind, const RECT *Area, UINT Seed)
{
    const RECT Whole = { 0, 0, WIDTH, HEIGHT };

    Fill(Area, Seed);
    if (Kind < KindBlt)
    {
        HDC Dc = GetDC(Window);

        Paint(Dc, Area);
        ReleaseDC(Window, Dc);
    }
    else
    {
        DXGI_PRESENT_PARAMETERS Parameters = {};
        RECT Dirty = *Area;
        ID3D11Texture2D *Buffer = NULL;
        HRESULT Hr = Chain->GetBuffer(0, IID_PPV_ARGS(&Buffer));

        if (!EqualRect(Area, &Whole) && Kind != KindFlipDiscard)
        {
            Parameters.DirtyRectsCount = 1;
            Parameters.pDirtyRects = &Dirty;
        }
        if (SUCCEEDED(Hr))
        {
            Context->UpdateSubresource(Buffer, 0, NULL, Pixels, WIDTH * sizeof(*Pixels), 0);
            Buffer->Release();
            Hr = Chain->Present1(0, 0, &Parameters);
        }
        ok(Hr == S_OK, "%s: Present1 returned %#lx\n", Names[Kind], Hr);
    }
}

static void Check(KIND Kind, const char *Step)
{
    const LONG Edge = First.right == Second.left ? First.right : First.left;
    POINT Origin = { 0, 0 };
    UINT Wrong[2] = { 0, 0 }, Total[2] = { 0, 0 };
    char Example[2][80] = { "", "" };
    BOOL Copied;

    Settle();
    ClientToScreen(Window, &Origin);
    Copied = BitBlt(Copy, 0, 0, WIDTH, HEIGHT, Screen, Origin.x, Origin.y, SRCCOPY);
    ok(Copied, "%s, %s: BitBlt from the screen failed\n", Names[Kind], Step);
    GdiFlush();
    for (LONG y = 3; y < HEIGHT; y += 28)
    {
        for (LONG x = 0; x < WIDTH; ++x)
        {
            const POINT Point = { Origin.x + x, Origin.y + y };
            const DWORD Pixel = Pixels[y * WIDTH + x];
            const DWORD Color = Shown[y * WIDTH + x] & 0xffffff, Wanted = Pixel & 0xffffff;
            const UINT Side = Point.x >= Edge;

            if ((x & 7) && abs(Point.x - Edge) > 3)
                continue;
            if (!PtInRect(&First, Point) && !PtInRect(&Second, Point))
                continue;
            ++Total[Side];
            if (Color != Wanted && !Wrong[Side]++)
                sprintf(Example[Side], "%ld,%ld shows %06lx, expected %06lx", x, y, Color, Wanted);
        }
    }
    for (UINT Side = 0; Side < 2; ++Side)
    {
        ok(Wrong[Side] == 0, "%s, %s: %u of %u pixels are wrong on the %s display, first %s\n", Names[Kind], Step,
           Wrong[Side], Total[Side], Side ? "right" : "left", Example[Side]);
    }
}

static void TestKind(KIND Kind)
{
    const RECT Whole = { 0, 0, WIDTH, HEIGHT }, Left = { 20, 20, 100, 100 }, Right = { 220, 60, 300, 160 };
    const RECT Middle = { 130, 40, 190, 120 };
    const LONG Edge = First.right == Second.left ? First.right : First.left;
    const LONG Top = (First.top > Second.top ? First.top : Second.top) + 60;
    const BOOL NoTransition = TRUE;
    HRESULT Hr;

    Fill(&Whole, 1);
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | (Kind == KindLayered ? WS_EX_LAYERED : 0), L"AcrossDisplays", L"",
                             WS_POPUP, Edge - WIDTH / 2, Top, WIDTH, HEIGHT, NULL, NULL, NULL, NULL);
    SetAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    if (Kind == KindLayered)
        SetLayeredWindowAttributes(Window, 0, 255, LWA_ALPHA);
    if (Kind >= KindBlt)
    {
        DXGI_SWAP_CHAIN_DESC1 Desc = {};

        Desc.Width = WIDTH;
        Desc.Height = HEIGHT;
        Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        Desc.BufferCount = Kind == KindBlt ? 1 : 2;
        Desc.SampleDesc.Count = 1;
        Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        Desc.SwapEffect = Kind == KindBlt ? DXGI_SWAP_EFFECT_SEQUENTIAL : Kind == KindFlip ? DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL
                                                                                           : DXGI_SWAP_EFFECT_FLIP_DISCARD;
        Hr = Factory->CreateSwapChainForHwnd(Device, Window, &Desc, NULL, NULL, &Chain);
        ok(Hr == S_OK, "%s: CreateSwapChainForHwnd returned %#lx\n", Names[Kind], Hr);
        if (!Chain)
        {
            DestroyWindow(Window);
            return;
        }
    }
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    if (Chain)
        Update(Kind, &Whole, 1);
    Check(Kind, "shown on both");
    Update(Kind, &Whole, 60);
    Check(Kind, "new content on both");
    Update(Kind, &Left, 120);
    Check(Kind, "update on the left");
    Update(Kind, &Right, 30);
    Check(Kind, "update on the right");
    Update(Kind, &Middle, 200);
    Check(Kind, "update over the edge");
    SetWindowPos(Window, NULL, Edge - 10, Top + 20, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Check(Kind, "moved to the right");
    Update(Kind, &Whole, 77);
    Check(Kind, "new content after the first move");
    SetWindowPos(Window, NULL, Edge + 20, Top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Check(Kind, "only on the right display");
    Update(Kind, &Whole, 90);
    Check(Kind, "new content on the right display");
    SetWindowPos(Window, NULL, Edge - WIDTH - 20, Top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Check(Kind, "only on the left display");
    Update(Kind, &Whole, 101);
    Check(Kind, "new content on the left display");
    SetWindowPos(Window, NULL, Edge - WIDTH / 2 - 1, Top + 10, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Check(Kind, "on both again");
    if (Chain)
    {
        Chain->Release();
        Chain = NULL;
        Context->ClearState();
        Context->Flush();
    }
    DestroyWindow(Window);
    Settle();
}

START_TEST(window_across_displays)
{
    HMODULE Dwm = LoadLibraryW(L"dwmapi.dll"), Runtime = LoadLibraryW(L"d3d11.dll");
    PFN_D3D11_CREATE_DEVICE Create = Runtime ? reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(Runtime, "D3D11CreateDevice")) : NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIDevice *Dxgi = NULL;
    WNDCLASSW Class = {};
    const BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB } };
    HGDIOBJ Previous;
    HBITMAP Bitmap;

    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    EnumDisplayMonitors(NULL, NULL, FindMonitor, 0);
    trace("displays %ld,%ld-%ld,%ld and %ld,%ld-%ld,%ld\n", First.left, First.top, First.right, First.bottom,
          Second.left, Second.top, Second.right, Second.bottom);
    if (IsRectEmpty(&Second) || (First.right != Second.left && First.left != Second.right))
    {
        skip("The test needs two displays side by side\n");
        return;
    }
    Flush = Dwm ? reinterpret_cast<PFN_FLUSH>(GetProcAddress(Dwm, "DwmFlush")) : NULL;
    SetAttribute = Dwm ? reinterpret_cast<PFN_SET_ATTRIBUTE>(GetProcAddress(Dwm, "DwmSetWindowAttribute")) : NULL;
    if (Create && FAILED(Create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                                D3D11_SDK_VERSION, &Device, NULL, &Context)))
        Create(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (Device && SUCCEEDED(Device->QueryInterface(IID_PPV_ARGS(&Dxgi))) && SUCCEEDED(Dxgi->GetAdapter(&Adapter)))
        Adapter->GetParent(IID_PPV_ARGS(&Factory));
    ok(Flush && SetAttribute && Factory, "The test needs DWM and a Direct3D 11 device\n");
    if (Flush && SetAttribute && Factory)
    {
        Class.lpfnWndProc = WindowProc;
        Class.lpszClassName = L"AcrossDisplays";
        RegisterClassW(&Class);
        Screen = GetDC(NULL);
        Copy = CreateCompatibleDC(Screen);
        Bitmap = CreateDIBSection(Copy, &Info, DIB_RGB_COLORS, reinterpret_cast<void **>(&Shown), NULL, 0);
        Previous = SelectObject(Copy, Bitmap);
        for (UINT Kind = 0; Kind < KindCount; ++Kind)
            TestKind(static_cast<KIND>(Kind));
        SelectObject(Copy, Previous);
        DeleteObject(Bitmap);
        DeleteDC(Copy);
        ReleaseDC(NULL, Screen);
        UnregisterClassW(L"AcrossDisplays", NULL);
    }
    if (Adapter)
        Adapter->Release();
    if (Dxgi)
        Dxgi->Release();
    if (Factory)
        Factory->Release();
    if (Context)
        Context->Release();
    if (Device)
        Device->Release();
}
