/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a window Direct3D draws fades as one picture when it opens and when it closes
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define WIN32_NO_STATUS
#include <apitest.h>
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <libernt/dwmframe.h>

#define GPU_BACK RGB(30, 160, 60)
#define GPU_BASE RGB(20, 20, 220)
#define GPU_FACE RGB(200, 30, 30)

typedef struct _GPU_WINDOW
{
    HWND Window;
    IDXGISwapChain *SwapChain;
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
} GPU_WINDOW;

static const WCHAR GpuClass[] = L"DwmGpuTransition";

static LRESULT CALLBACK
GpuWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        HBRUSH Brush = CreateSolidBrush((COLORREF)GetWindowLongPtrW(Window, GWLP_USERDATA));

        FillRect(Dc, &Paint.rcPaint, Brush);
        DeleteObject(Brush);
        EndPaint(Window, &Paint);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static COLORREF
GpuScreen(HWND Window)
{
    RECT Rect;
    COLORREF Color;
    HDC Dc = GetDC(NULL);

    GetWindowRect(Window, &Rect);
    Color = GetPixel(Dc, (Rect.left + Rect.right) / 2, (Rect.top + Rect.bottom) / 2);
    ReleaseDC(NULL, Dc);
    return Color;
}

static VOID
CheckFade(PCSTR Name, PCSTR Stage, COLORREF Seen, double Alpha)
{
    LONG Red = (LONG)(GetRValue(GPU_FACE) * Alpha + GetRValue(GPU_BACK) * (1.0 - Alpha) + 0.5);
    LONG Green = (LONG)(GetGValue(GPU_FACE) * Alpha + GetGValue(GPU_BACK) * (1.0 - Alpha) + 0.5);
    LONG Blue = (LONG)(GetBValue(GPU_FACE) * Alpha + GetBValue(GPU_BACK) * (1.0 - Alpha) + 0.5);

    ok(abs(GetRValue(Seen) - Red) <= 4 && abs(GetGValue(Seen) - Green) <= 4 && abs(GetBValue(Seen) - Blue) <= 4,
       "%s: %s the window shows 0x%06lx instead of its Direct3D picture at %.3f opacity, 0x%06lx\n", Name, Stage, Seen,
       Alpha, (ULONG)RGB(Red, Green, Blue));
}

static BOOL
OpenGpuWindow(PCSTR Name, DXGI_SWAP_EFFECT Effect, UINT Progress, GPU_WINDOW *Gpu)
{
    static const float Face[4] = { 200 / 255.0f, 30 / 255.0f, 30 / 255.0f, 1.0f };
    DXGI_SWAP_CHAIN_DESC Desc = { 0 };
    ID3D11RenderTargetView *View = NULL;
    ID3D11Texture2D *Buffer = NULL;
    HRESULT hr;
    RECT Client;

    ZeroMemory(Gpu, sizeof(*Gpu));
    Gpu->Window = CreateWindowExW(WS_EX_TOPMOST, GpuClass, L"", WS_OVERLAPPED | WS_CAPTION, 100, 80, 600, 440, NULL, NULL,
                                  GetModuleHandleW(NULL), NULL);
    ok(Gpu->Window != NULL, "%s: the window could not be created\n", Name);
    if (!Gpu->Window)
        return FALSE;
    SetWindowLongPtrW(Gpu->Window, GWLP_USERDATA, (LONG_PTR)GPU_BASE);
    SetPropW(Gpu->Window, DWM_PROP_TRANSITION_PROGRESS, (HANDLE)(ULONG_PTR)(Progress + 1));
    ShowWindow(Gpu->Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Gpu->Window);
    GetClientRect(Gpu->Window, &Client);
    Desc.BufferDesc.Width = Client.right;
    Desc.BufferDesc.Height = Client.bottom;
    Desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = Effect == DXGI_SWAP_EFFECT_DISCARD ? 1 : 2;
    Desc.OutputWindow = Gpu->Window;
    Desc.Windowed = TRUE;
    Desc.SwapEffect = Effect;
    hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Desc,
                                       &Gpu->SwapChain, &Gpu->Device, NULL, &Gpu->Context);
    ok(hr == S_OK, "%s: D3D11CreateDeviceAndSwapChain returned %#lx\n", Name, hr);
    if (FAILED(hr))
        return FALSE;
    hr = IDXGISwapChain_GetBuffer(Gpu->SwapChain, 0, &IID_ID3D11Texture2D, (void **)&Buffer);
    ok(hr == S_OK, "%s: GetBuffer returned %#lx\n", Name, hr);
    if (FAILED(hr))
        return FALSE;
    hr = ID3D11Device_CreateRenderTargetView(Gpu->Device, (ID3D11Resource *)Buffer, NULL, &View);
    ok(hr == S_OK, "%s: CreateRenderTargetView returned %#lx\n", Name, hr);
    ID3D11Texture2D_Release(Buffer);
    if (FAILED(hr))
        return FALSE;
    ID3D11DeviceContext_ClearRenderTargetView(Gpu->Context, View, Face);
    ID3D11RenderTargetView_Release(View);
    hr = IDXGISwapChain_Present(Gpu->SwapChain, 0, 0);
    ok(hr == S_OK, "%s: Present returned %#lx\n", Name, hr);
    DwmFlush();
    return SUCCEEDED(hr);
}

static VOID
CloseGpuWindow(GPU_WINDOW *Gpu)
{
    if (Gpu->Window)
        DestroyWindow(Gpu->Window);
    if (Gpu->SwapChain)
        IDXGISwapChain_Release(Gpu->SwapChain);
    if (Gpu->Context)
        ID3D11DeviceContext_Release(Gpu->Context);
    if (Gpu->Device)
        ID3D11Device_Release(Gpu->Device);
    ZeroMemory(Gpu, sizeof(*Gpu));
}

static VOID
SetCloseProgress(HWND Back, UINT Progress)
{
    SetPropW(GetDesktopWindow(), DWM_PROP_CLOSE_TRANSITION_PROGRESS, (HANDLE)(ULONG_PTR)(Progress + 1));
    RedrawWindow(Back, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    DwmFlush();
}

static VOID
TestEffect(HWND Back, PCSTR Name, DXGI_SWAP_EFFECT Effect)
{
    GPU_WINDOW Gpu;

    SetCloseProgress(Back, 500);
    if (OpenGpuWindow(Name, Effect, 1000, &Gpu))
    {
        ok(GpuScreen(Gpu.Window) == GPU_FACE, "%s: once open the window shows 0x%06lx\n", Name, GpuScreen(Gpu.Window));
        ShowWindow(Gpu.Window, SW_HIDE);
        DwmFlush();
        CheckFade(Name, "half way through closing after it hid", GpuScreen(Gpu.Window), 0.5);
        SetCloseProgress(Back, 1000);
        ok(GpuScreen(Gpu.Window) == GPU_BACK, "%s: once closed the window still shows 0x%06lx\n", Name,
           GpuScreen(Gpu.Window));
    }
    CloseGpuWindow(&Gpu);

    SetCloseProgress(Back, 500);
    if (OpenGpuWindow(Name, Effect, 1000, &Gpu))
    {
        CloseGpuWindow(&Gpu);
        DwmFlush();
        CheckFade(Name, "half way through closing after it was destroyed", GpuScreen(Back), 0.5);
    }
    CloseGpuWindow(&Gpu);
    SetCloseProgress(Back, 1000);

    if (OpenGpuWindow(Name, Effect, 500, &Gpu))
        CheckFade(Name, "half way through opening", GpuScreen(Gpu.Window), 0.5);
    CloseGpuWindow(&Gpu);
    SetCloseProgress(Back, 1000);
}

START_TEST(gpu_transition)
{
    HWND Desktop = GetDesktopWindow(), Back;
    HANDLE Open = GetPropW(Desktop, DWM_PROP_OPEN_TRANSITION), Close = GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION);
    HANDLE OpenCurve = GetPropW(Desktop, DWM_PROP_OPEN_TRANSITION_CURVE);
    HANDLE CloseCurve = GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE);
    ANIMATIONINFO Saved = { sizeof(Saved) }, Animate = { sizeof(Animate), 1 };
    WNDCLASSW Class = { 0 };

    SetCursorPos(0, 0);
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Saved), &Saved, 0);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Animate), &Animate, 0);
    SetPropW(Desktop, DWM_PROP_OPEN_TRANSITION, (HANDLE)(ULONG_PTR)DWM_OPEN_TRANSITION_PACK(950, 160));
    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION, (HANDLE)(ULONG_PTR)DWM_OPEN_TRANSITION_PACK(950, 160));
    SetPropW(Desktop, DWM_PROP_OPEN_TRANSITION_CURVE, (HANDLE)(ULONG_PTR)DWM_TRANSITION_CURVE(0, 0, 255, 255));
    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE, (HANDLE)(ULONG_PTR)DWM_TRANSITION_CURVE(0, 0, 255, 255));
    Class.lpfnWndProc = GpuWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = GpuClass;
    RegisterClassW(&Class);
    Back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, GpuClass, L"", WS_POPUP, 40, 20, 720, 560, NULL, NULL,
                           Class.hInstance, NULL);
    ok(Back != NULL, "The window behind could not be created\n");
    if (Back)
    {
        SetWindowLongPtrW(Back, GWLP_USERDATA, (LONG_PTR)GPU_BACK);
        ShowWindow(Back, SW_SHOWNOACTIVATE);
        UpdateWindow(Back);
        TestEffect(Back, "copied frames", DXGI_SWAP_EFFECT_DISCARD);
        TestEffect(Back, "flipped frames", DXGI_SWAP_EFFECT_FLIP_DISCARD);
        DestroyWindow(Back);
    }
    UnregisterClassW(GpuClass, Class.hInstance);
    RemovePropW(Desktop, DWM_PROP_CLOSE_TRANSITION_PROGRESS);
    RemovePropW(Desktop, DWM_PROP_OPEN_TRANSITION);
    RemovePropW(Desktop, DWM_PROP_OPEN_TRANSITION_CURVE);
    RemovePropW(Desktop, DWM_PROP_CLOSE_TRANSITION);
    RemovePropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE);
    if (Open)
        SetPropW(Desktop, DWM_PROP_OPEN_TRANSITION, Open);
    if (OpenCurve)
        SetPropW(Desktop, DWM_PROP_OPEN_TRANSITION_CURVE, OpenCurve);
    if (Close)
        SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION, Close);
    if (CloseCurve)
        SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE, CloseCurve);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0);
}
