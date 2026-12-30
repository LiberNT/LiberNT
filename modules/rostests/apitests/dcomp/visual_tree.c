/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests retained DirectComposition visual trees, transforms, rounded clips, animations, and D3D12 composition
 * COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#define COBJMACROS
#define WIDL_C_INLINE_WRAPPERS
#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <dcomp.h>
#include <psapi.h>

#ifndef DCOMPOSITION_ERROR_WINDOW_ALREADY_COMPOSED
#define DCOMPOSITION_ERROR_WINDOW_ALREADY_COMPOSED ((HRESULT)0x88980801)
#endif

typedef HRESULT (WINAPI *PD3D11CREATEDEVICE)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT,
                                             const D3D_FEATURE_LEVEL *, UINT, UINT, ID3D11Device **,
                                             D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);
typedef HRESULT (WINAPI *PD3D12CREATEDEVICE)(IUnknown *, D3D_FEATURE_LEVEL, REFIID, void **);
typedef HRESULT (WINAPI *PCREATEDXGIFACTORY1)(REFIID, void **);
typedef HRESULT (WINAPI *PDCOMPOSITIONCREATEDEVICE)(IDXGIDevice *, REFIID, void **);

static LRESULT CALLBACK
SolidBackdropProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (Message == WM_ERASEBKGND)
        return 1;
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HBRUSH Brush;
        RECT Rect;

        BeginPaint(Window, &Paint);
        GetClientRect(Window, &Rect);
        Brush = CreateSolidBrush(RGB(0, 0, 240));
        FillRect(Paint.hdc, &Rect, Brush);
        DeleteObject(Brush);
        EndPaint(Window, &Paint);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static LRESULT CALLBACK
NoRedirProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static BOOL
ColorNear(
    _In_ COLORREF Color,
    _In_ int R,
    _In_ int G,
    _In_ int B,
    _In_ int Tol)
{
    int dr = (int)GetRValue(Color) - R;
    int dg = (int)GetGValue(Color) - G;
    int db = (int)GetBValue(Color) - B;

    return dr >= -Tol && dr <= Tol &&
           dg >= -Tol && dg <= Tol &&
           db >= -Tol && db <= Tol;
}

static COLORREF
ScreenPixel(
    _In_ HWND Window,
    _In_ int X,
    _In_ int Y)
{
    POINT Point = {X, Y};
    COLORREF Color;
    HDC Screen;

    ClientToScreen(Window, &Point);
    Screen = GetDC(NULL);
    Color = GetPixel(Screen, Point.x, Point.y);
    ReleaseDC(NULL, Screen);
    return Color;
}

static void
Pump(
    _In_ DWORD Milliseconds)
{
    DWORD Start = GetTickCount();
    MSG Message;

    while (GetTickCount() - Start < Milliseconds)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
        Sleep(20);
    }
}

/* An animation's end value holds once its duration has passed since the commit was consumed. */
static void
PumpPastAnimationEnd(
    _In_ const LARGE_INTEGER *Consumed,
    _In_ double Seconds)
{
    LARGE_INTEGER Frequency, Now;
    LONGLONG End;
    MSG Message;

    QueryPerformanceFrequency(&Frequency);
    End = Consumed->QuadPart + (LONGLONG)(Seconds * (double)Frequency.QuadPart);
    for (;;)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
        QueryPerformanceCounter(&Now);
        if (Now.QuadPart > End)
            return;
        MsgWaitForMultipleObjects(0, NULL, FALSE,
                                  (DWORD)((End - Now.QuadPart) * 1000 / Frequency.QuadPart) + 1,
                                  QS_ALLINPUT);
    }
}

static void
ComposeFrame(void)
{
    HRESULT (WINAPI *Flush)(void) = (HRESULT (WINAPI *)(void))GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    HRESULT hr = E_NOTIMPL;

    if (Flush && SUCCEEDED(hr = Flush()))
        hr = Flush();
    ok(hr == S_OK, "DwmFlush failed, hr %#lx\n", hr);
}

/* An animation's end state, waited for with a hang guard only. */
static COLORREF
WaitScreenColor(
    _In_ HWND Window,
    _In_ int X,
    _In_ int Y,
    _In_ int R,
    _In_ int G,
    _In_ int B,
    _In_ int Tol)
{
    DWORD Start = GetTickCount();
    COLORREF Color;

    for (;;)
    {
        Color = ScreenPixel(Window, X, Y);
        if (ColorNear(Color, R, G, B, Tol) || GetTickCount() - Start >= 10000)
            return Color;
        Pump(20);
    }
}

static HRESULT
CreateCompSwapChain(
    _In_ IDXGIFactory2 *Factory,
    _In_ ID3D11Device *Device,
    _In_ ID3D11DeviceContext *Context,
    _In_ UINT Width,
    _In_ UINT Height,
    _In_ const float Color[4],
    _Out_ IDXGISwapChain1 **OutChain)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = {0};
    IDXGISwapChain1 *Chain = NULL;
    ID3D11Texture2D *Back = NULL;
    ID3D11RenderTargetView *Rtv = NULL;
    HRESULT hr;

    *OutChain = NULL;
    Desc.Width = Width;
    Desc.Height = Height;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.Scaling = DXGI_SCALING_STRETCH;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    Desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    hr = IDXGIFactory2_CreateSwapChainForComposition(Factory, (IUnknown *)Device, &Desc, NULL, &Chain);
    if (FAILED(hr))
        return hr;
    hr = IDXGISwapChain1_GetBuffer(Chain, 0, &IID_ID3D11Texture2D, (void **)&Back);
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Back, NULL, &Rtv);
    if (SUCCEEDED(hr))
    {
        ID3D11DeviceContext_ClearRenderTargetView(Context, Rtv, Color);
        hr = IDXGISwapChain1_Present(Chain, 0, 0);
    }
    if (Rtv)
        ID3D11RenderTargetView_Release(Rtv);
    if (Back)
        ID3D11Texture2D_Release(Back);
    if (FAILED(hr))
    {
        IDXGISwapChain1_Release(Chain);
        return hr;
    }
    *OutChain = Chain;
    return S_OK;
}

START_TEST(visual_tree_multi_surface)
{
    static const WCHAR BackdropClass[] = L"DCompTreeBackdrop";
    static const WCHAR HostClass[] = L"DCompTreeHost";
    static const float Red[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    static const float Green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    static const float Yellow[4] = {1.0f, 1.0f, 0.0f, 1.0f};
    WNDCLASSW Wc = {0};
    PD3D11CREATEDEVICE CreateDevice;
    PDCOMPOSITIONCREATEDEVICE CreateComposition;
    HMODULE D3d11, Dcomp;
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    IDXGIDevice *DxgiDevice = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIFactory2 *Factory = NULL;
    IDXGISwapChain1 *RedChain = NULL, *GreenChain = NULL;
    IDCompositionDevice *Comp = NULL;
    IDCompositionTarget *Target = NULL, *DupTarget = NULL;
    IDCompositionVisual *Root = NULL, *VRed = NULL, *VGreen = NULL, *VSurf = NULL;
    IDCompositionSurface *Surface = NULL;
    HWND Backdrop = NULL, Host = NULL;
    HRESULT hr;

    D3d11 = LoadLibraryW(L"d3d11.dll");
    Dcomp = LoadLibraryW(L"dcomp.dll");
    CreateDevice = D3d11 ? (PD3D11CREATEDEVICE)GetProcAddress(D3d11, "D3D11CreateDevice") : NULL;
    CreateComposition = Dcomp ? (PDCOMPOSITIONCREATEDEVICE)GetProcAddress(Dcomp, "DCompositionCreateDevice") : NULL;
    if (!CreateDevice || !CreateComposition)
    {
        skip("d3d11 or dcomp unavailable\n");
        return;
    }

    Wc.hInstance = GetModuleHandleW(NULL);
    Wc.lpfnWndProc = SolidBackdropProc;
    Wc.lpszClassName = BackdropClass;
    RegisterClassW(&Wc);
    Wc.lpfnWndProc = NoRedirProc;
    Wc.lpszClassName = HostClass;
    RegisterClassW(&Wc);

    Backdrop = CreateWindowExW(WS_EX_TOPMOST, BackdropClass, L"backdrop", WS_POPUP | WS_VISIBLE,
                               80, 80, 260, 200, NULL, NULL, Wc.hInstance, NULL);
    Host = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP, HostClass, L"host", WS_POPUP | WS_VISIBLE,
                           80, 80, 260, 200, NULL, NULL, Wc.hInstance, NULL);
    ok(Backdrop != NULL && Host != NULL, "window creation failed\n");
    if (!Backdrop || !Host)
        goto cleanup;

    InvalidateRect(Backdrop, NULL, TRUE);
    UpdateWindow(Backdrop);
    SetWindowPos(Host, HWND_TOPMOST, 80, 80, 260, 200, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    Pump(250);

    hr = CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                      D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(hr))
    {
        skip("D3D11CreateDevice failed, hr %#lx\n", hr);
        goto cleanup;
    }
    hr = ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&DxgiDevice);
    if (SUCCEEDED(hr))
        hr = IDXGIDevice_GetAdapter(DxgiDevice, &Adapter);
    if (SUCCEEDED(hr))
        hr = IDXGIAdapter_GetParent(Adapter, &IID_IDXGIFactory2, (void **)&Factory);
    ok(hr == S_OK, "DXGI setup failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto cleanup;

    hr = CreateCompSwapChain(Factory, Device, Context, 64, 64, Red, &RedChain);
    ok(hr == S_OK, "Red swapchain failed, hr %#lx\n", hr);
    hr = CreateCompSwapChain(Factory, Device, Context, 64, 64, Green, &GreenChain);
    ok(hr == S_OK, "Green swapchain failed, hr %#lx\n", hr);
    if (!RedChain || !GreenChain)
        goto cleanup;

    hr = CreateComposition(DxgiDevice, &IID_IDCompositionDevice, (void **)&Comp);
    ok(hr == S_OK, "DCompositionCreateDevice failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto cleanup;

    hr = IDCompositionDevice_CreateTargetForHwnd(Comp, Host, TRUE, &Target);
    ok(hr == S_OK, "CreateTargetForHwnd failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto cleanup;

    hr = IDCompositionDevice_CreateTargetForHwnd(Comp, Host, TRUE, &DupTarget);
    ok(hr == DCOMPOSITION_ERROR_WINDOW_ALREADY_COMPOSED,
       "duplicate topmost target returned %#lx, expected %#lx\n",
       hr, DCOMPOSITION_ERROR_WINDOW_ALREADY_COMPOSED);
    if (DupTarget)
    {
        IDCompositionTarget_Release(DupTarget);
        DupTarget = NULL;
    }

    hr = IDCompositionDevice_CreateVisual(Comp, &Root);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &VRed);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &VGreen);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &VSurf);
    if (SUCCEEDED(hr))
    {
        hr = IDCompositionDevice_CreateSurface(Comp, 48, 48, DXGI_FORMAT_B8G8R8A8_UNORM,
                                               DXGI_ALPHA_MODE_PREMULTIPLIED, &Surface);
        ok(hr == S_OK, "CreateSurface failed, hr %#lx\n", hr);
    }
    if (SUCCEEDED(hr))
    {
        ID3D11Texture2D *Tex = NULL;
        POINT Offset = {0, 0};
        hr = IDCompositionSurface_BeginDraw(Surface, NULL, &IID_ID3D11Texture2D, (void **)&Tex, &Offset);
        ok(hr == S_OK && Tex != NULL, "Surface BeginDraw failed, hr %#lx\n", hr);
        if (SUCCEEDED(hr) && Tex)
        {
            ID3D11RenderTargetView *Rtv = NULL;
            if (SUCCEEDED(ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Tex, NULL, &Rtv)))
            {
                ID3D11DeviceContext_ClearRenderTargetView(Context, Rtv, Yellow);
                ID3D11RenderTargetView_Release(Rtv);
            }
            ID3D11Texture2D_Release(Tex);
            hr = IDCompositionSurface_EndDraw(Surface);
            ok(hr == S_OK, "Surface EndDraw failed, hr %#lx\n", hr);
        }
    }

    if (SUCCEEDED(hr))
    {
        IDCompositionVisual_SetContent(VRed, (IUnknown *)RedChain);
        IDCompositionVisual_SetOffsetX(VRed, 20.0f);
        IDCompositionVisual_SetOffsetY(VRed, 20.0f);

        IDCompositionVisual_SetContent(VGreen, (IUnknown *)GreenChain);
        IDCompositionVisual_SetOffsetX(VGreen, 52.0f);
        IDCompositionVisual_SetOffsetY(VGreen, 20.0f);

        IDCompositionVisual_SetContent(VSurf, (IUnknown *)Surface);
        IDCompositionVisual_SetOffsetX(VSurf, 140.0f);
        IDCompositionVisual_SetOffsetY(VSurf, 20.0f);

        IDCompositionVisual_AddVisual(Root, VRed, FALSE, NULL);
        IDCompositionVisual_AddVisual(Root, VGreen, TRUE, VRed);
        IDCompositionVisual_AddVisual(Root, VSurf, TRUE, VGreen);
        IDCompositionTarget_SetRoot(Target, Root);

        hr = IDCompositionDevice_Commit(Comp);
        ok(hr == S_OK, "Commit failed, hr %#lx\n", hr);
        IDCompositionDevice_WaitForCommitCompletion(Comp);
        Pump(300);

        {
            COLORREF PxRed = ScreenPixel(Host, 36, 52);
            COLORREF PxOverlap = ScreenPixel(Host, 68, 52);
            COLORREF PxYellow = ScreenPixel(Host, 164, 44);
            COLORREF PxBackdrop = ScreenPixel(Host, 220, 44);

            ok(ColorNear(PxRed, 255, 0, 0, 32), "Red visual pixel = %#lx\n", PxRed);
            ok(ColorNear(PxOverlap, 0, 255, 0, 32), "Overlap pixel (Green above Red) = %#lx\n", PxOverlap);
            ok(ColorNear(PxYellow, 255, 255, 0, 32), "IDCompositionSurface Yellow pixel = %#lx\n", PxYellow);
            ok(ColorNear(PxBackdrop, 0, 0, 240, 32), "Uncovered WS_EX_NOREDIRECTIONBITMAP pixel = %#lx\n", PxBackdrop);
        }

        /* Verify Commit() atomicity: change OffsetY without Commit(), pixels must stay unchanged. */
        IDCompositionVisual_SetOffsetY(VRed, 100.0f);
        Pump(200);
        {
            COLORREF PxOld = ScreenPixel(Host, 36, 52);
            COLORREF PxNew = ScreenPixel(Host, 36, 130);
            ok(ColorNear(PxOld, 255, 0, 0, 32), "Before Commit(), old pos should still be Red, got %#lx\n", PxOld);
            ok(ColorNear(PxNew, 0, 0, 240, 32), "Before Commit(), new pos should still be Blue, got %#lx\n", PxNew);
        }

        hr = IDCompositionDevice_Commit(Comp);
        ok(hr == S_OK, "Second Commit failed, hr %#lx\n", hr);
        IDCompositionDevice_WaitForCommitCompletion(Comp);
        Pump(300);
        {
            COLORREF PxOld = ScreenPixel(Host, 36, 52);
            COLORREF PxNew = ScreenPixel(Host, 36, 130);
            ok(ColorNear(PxOld, 0, 0, 240, 32), "After Commit(), old pos should revert to Blue, got %#lx\n", PxOld);
            ok(ColorNear(PxNew, 255, 0, 0, 32), "After Commit(), new pos should be Red, got %#lx\n", PxNew);
        }
    }

cleanup:
    if (Surface) IDCompositionSurface_Release(Surface);
    if (VSurf) IDCompositionVisual_Release(VSurf);
    if (VGreen) IDCompositionVisual_Release(VGreen);
    if (VRed) IDCompositionVisual_Release(VRed);
    if (Root) IDCompositionVisual_Release(Root);
    if (Target) IDCompositionTarget_Release(Target);
    if (Comp) IDCompositionDevice_Release(Comp);
    if (GreenChain) IDXGISwapChain1_Release(GreenChain);
    if (RedChain) IDXGISwapChain1_Release(RedChain);
    if (Factory) IDXGIFactory2_Release(Factory);
    if (Adapter) IDXGIAdapter_Release(Adapter);
    if (DxgiDevice) IDXGIDevice_Release(DxgiDevice);
    if (Context) ID3D11DeviceContext_Release(Context);
    if (Device) ID3D11Device_Release(Device);
    if (Host) DestroyWindow(Host);
    if (Backdrop) DestroyWindow(Backdrop);
}

START_TEST(visual_tree_transforms_clip_anim)
{
    static const WCHAR BackdropClass[] = L"DCompAnimBackdrop";
    static const WCHAR HostClass[] = L"DCompAnimHost";
    static const float Red[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    static const float Green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    WNDCLASSW Wc = {0};
    PD3D11CREATEDEVICE CreateDevice;
    PDCOMPOSITIONCREATEDEVICE CreateComposition;
    HMODULE D3d11, Dcomp;
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    IDXGIDevice *DxgiDevice = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIFactory2 *Factory = NULL;
    IDXGISwapChain1 *RedChain = NULL, *GreenChain = NULL;
    IDCompositionDevice *Comp = NULL;
    IDCompositionTarget *Target = NULL;
    IDCompositionVisual *Root = NULL, *VClip = NULL, *VScale = NULL, *VEffect = NULL, *VAnim = NULL, *VJump = NULL;
    IDCompositionRectangleClip *Clip = NULL;
    IDCompositionScaleTransform *Scale = NULL;
    IDCompositionEffectGroup *Effect = NULL;
    IDCompositionAnimation *Anim = NULL, *JumpAnim = NULL;
    LARGE_INTEGER Consumed;
    HWND Backdrop = NULL, Host = NULL;
    HRESULT hr;

    D3d11 = LoadLibraryW(L"d3d11.dll");
    Dcomp = LoadLibraryW(L"dcomp.dll");
    CreateDevice = D3d11 ? (PD3D11CREATEDEVICE)GetProcAddress(D3d11, "D3D11CreateDevice") : NULL;
    CreateComposition = Dcomp ? (PDCOMPOSITIONCREATEDEVICE)GetProcAddress(Dcomp, "DCompositionCreateDevice") : NULL;
    if (!CreateDevice || !CreateComposition)
    {
        skip("d3d11 or dcomp unavailable\n");
        return;
    }

    Wc.hInstance = GetModuleHandleW(NULL);
    Wc.lpfnWndProc = SolidBackdropProc;
    Wc.lpszClassName = BackdropClass;
    RegisterClassW(&Wc);
    Wc.lpfnWndProc = NoRedirProc;
    Wc.lpszClassName = HostClass;
    RegisterClassW(&Wc);

    Backdrop = CreateWindowExW(WS_EX_TOPMOST, BackdropClass, L"backdrop2", WS_POPUP | WS_VISIBLE,
                               80, 80, 320, 240, NULL, NULL, Wc.hInstance, NULL);
    Host = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP, HostClass, L"host2", WS_POPUP | WS_VISIBLE,
                           80, 80, 320, 240, NULL, NULL, Wc.hInstance, NULL);
    ok(Backdrop != NULL && Host != NULL, "window creation failed\n");
    if (!Backdrop || !Host)
        goto cleanup;

    InvalidateRect(Backdrop, NULL, TRUE);
    UpdateWindow(Backdrop);
    SetWindowPos(Host, HWND_TOPMOST, 80, 80, 320, 240, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    Pump(250);

    hr = CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                      D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(hr))
    {
        skip("D3D11CreateDevice failed, hr %#lx\n", hr);
        goto cleanup;
    }
    hr = ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&DxgiDevice);
    if (SUCCEEDED(hr)) hr = IDXGIDevice_GetAdapter(DxgiDevice, &Adapter);
    if (SUCCEEDED(hr)) hr = IDXGIAdapter_GetParent(Adapter, &IID_IDXGIFactory2, (void **)&Factory);
    if (FAILED(hr))
        goto cleanup;

    hr = CreateCompSwapChain(Factory, Device, Context, 80, 80, Red, &RedChain);
    ok(hr == S_OK, "Red swapchain failed, hr %#lx\n", hr);
    hr = CreateCompSwapChain(Factory, Device, Context, 40, 40, Green, &GreenChain);
    ok(hr == S_OK, "Green swapchain failed, hr %#lx\n", hr);
    if (!RedChain || !GreenChain)
        goto cleanup;

    hr = CreateComposition(DxgiDevice, &IID_IDCompositionDevice, (void **)&Comp);
    ok(hr == S_OK, "DCompositionCreateDevice failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto cleanup;

    hr = IDCompositionDevice_CreateTargetForHwnd(Comp, Host, TRUE, &Target);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &Root);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &VClip);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &VScale);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &VEffect);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &VAnim);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateRectangleClip(Comp, &Clip);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateScaleTransform(Comp, &Scale);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateEffectGroup(Comp, &Effect);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateAnimation(Comp, &Anim);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &VJump);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateAnimation(Comp, &JumpAnim);
    ok(hr == S_OK, "DComp object creation failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto cleanup;

    /* 1. Rounded rectangle clip on 80x80 Red visual at (10, 10) with R=28 */
    IDCompositionRectangleClip_SetLeft(Clip, 0.0f);
    IDCompositionRectangleClip_SetTop(Clip, 0.0f);
    IDCompositionRectangleClip_SetRight(Clip, 80.0f);
    IDCompositionRectangleClip_SetBottom(Clip, 80.0f);
    IDCompositionRectangleClip_SetTopLeftRadiusX(Clip, 28.0f);
    IDCompositionRectangleClip_SetTopLeftRadiusY(Clip, 28.0f);
    IDCompositionRectangleClip_SetTopRightRadiusX(Clip, 28.0f);
    IDCompositionRectangleClip_SetTopRightRadiusY(Clip, 28.0f);
    IDCompositionRectangleClip_SetBottomLeftRadiusX(Clip, 28.0f);
    IDCompositionRectangleClip_SetBottomLeftRadiusY(Clip, 28.0f);
    IDCompositionRectangleClip_SetBottomRightRadiusX(Clip, 28.0f);
    IDCompositionRectangleClip_SetBottomRightRadiusY(Clip, 28.0f);
    IDCompositionVisual_SetContent(VClip, (IUnknown *)RedChain);
    IDCompositionVisual_SetOffsetX(VClip, 10.0f);
    IDCompositionVisual_SetOffsetY(VClip, 10.0f);
    IDCompositionVisual_SetClipObject(VClip, (IDCompositionClip *)Clip);

    /* 2. 2x Scale transform on 40x40 Green visual at (110, 10) -> covers [110..190, 10..90] */
    IDCompositionScaleTransform_SetScaleX(Scale, 2.0f);
    IDCompositionScaleTransform_SetScaleY(Scale, 2.0f);
    IDCompositionVisual_SetContent(VScale, (IUnknown *)GreenChain);
    IDCompositionVisual_SetOffsetX(VScale, 110.0f);
    IDCompositionVisual_SetOffsetY(VScale, 10.0f);
    IDCompositionVisual_SetTransformObject(VScale, (IDCompositionTransform *)Scale);

    /* 3. EffectGroup with 0.5 opacity on 80x80 Red visual at (210, 10) over Blue(0,0,240) */
    IDCompositionEffectGroup_SetOpacity(Effect, 0.5f);
    IDCompositionVisual_SetContent(VEffect, (IUnknown *)RedChain);
    IDCompositionVisual_SetOffsetX(VEffect, 210.0f);
    IDCompositionVisual_SetOffsetY(VEffect, 10.0f);
    IDCompositionVisual_SetEffect(VEffect, (IDCompositionEffect *)Effect);

    /* 4. Server-side Animation on 40x40 Green visual at y=130 moving x: 10 -> 140 over 0.30s */
    IDCompositionAnimation_AddCubic(Anim, 0.0, 10.0f, 433.33f, 0.0f, 0.0f);
    IDCompositionAnimation_End(Anim, 0.30, 140.0f);
    IDCompositionVisual_SetContent(VAnim, (IUnknown *)GreenChain);
    IDCompositionVisual_SetOffsetY(VAnim, 130.0f);
    IDCompositionVisual_SetOffsetXAnimation(VAnim, Anim);

    /* 5. Animation holding x = 10 until it ends at 0.30s on x = 140, at y = 185 */
    IDCompositionAnimation_AddCubic(JumpAnim, 0.0, 10.0f, 0.0f, 0.0f, 0.0f);
    IDCompositionAnimation_End(JumpAnim, 0.30, 140.0f);
    IDCompositionVisual_SetContent(VJump, (IUnknown *)GreenChain);
    IDCompositionVisual_SetOffsetY(VJump, 185.0f);
    IDCompositionVisual_SetOffsetXAnimation(VJump, JumpAnim);

    IDCompositionVisual_AddVisual(Root, VClip, FALSE, NULL);
    IDCompositionVisual_AddVisual(Root, VScale, TRUE, VClip);
    IDCompositionVisual_AddVisual(Root, VEffect, TRUE, VScale);
    IDCompositionVisual_AddVisual(Root, VAnim, TRUE, VEffect);
    IDCompositionVisual_AddVisual(Root, VJump, TRUE, VAnim);
    IDCompositionTarget_SetRoot(Target, Root);

    hr = IDCompositionDevice_Commit(Comp);
    ok(hr == S_OK, "Commit failed, hr %#lx\n", hr);
    IDCompositionDevice_WaitForCommitCompletion(Comp);
    QueryPerformanceCounter(&Consumed);
    Pump(650);
    PumpPastAnimationEnd(&Consumed, 0.30);

    {
        COLORREF ClipCenter = ScreenPixel(Host, 50, 50);
        COLORREF ClipCorner = ScreenPixel(Host, 12, 12);
        COLORREF ScaleFar = ScreenPixel(Host, 175, 75);
        COLORREF OpacityPx = ScreenPixel(Host, 250, 50);
        COLORREF AnimEndPx = ScreenPixel(Host, 160, 150);
        COLORREF AnimStartPx = ScreenPixel(Host, 25, 150);
        COLORREF JumpEndPx = ScreenPixel(Host, 160, 200);
        COLORREF JumpStartPx = ScreenPixel(Host, 25, 200);

        ok(ColorNear(ClipCenter, 255, 0, 0, 32), "Rounded clip center should be Red, got %#lx\n", ClipCenter);
        ok(ColorNear(ClipCorner, 0, 0, 240, 32), "Rounded clip corner should be clipped to Blue, got %#lx\n", ClipCorner);
        ok(ColorNear(ScaleFar, 0, 255, 0, 32), "Scaled 2x visual far corner should be Green, got %#lx\n", ScaleFar);
        ok(ColorNear(OpacityPx, 128, 0, 120, 36), "0.5 opacity Red over Blue should blend (~128,0,120), got %#lx\n", OpacityPx);
        ok(ColorNear(AnimEndPx, 0, 255, 0, 32), "Animated visual end pos should be Green, got %#lx\n", AnimEndPx);
        ok(ColorNear(AnimStartPx, 0, 0, 240, 32), "Animated visual start pos should now be Blue, got %#lx\n", AnimStartPx);
        ok(ColorNear(JumpEndPx, 0, 255, 0, 32), "Animation end value should be shown, got %#lx\n", JumpEndPx);
        ok(ColorNear(JumpStartPx, 0, 0, 240, 32), "Animation held value should be gone, got %#lx\n", JumpStartPx);
    }

    /* 6. An offset leaves the animation of the other axis alone, running or ended, and a repeated animation ends on its end value */
    {
        IDCompositionAnimation *HoldAnim = NULL, *RepeatAnim = NULL;
        COLORREF Pixel;

        hr = IDCompositionDevice_CreateAnimation(Comp, &HoldAnim);
        ok(hr == S_OK, "CreateAnimation failed, hr %#lx\n", hr);
        hr = IDCompositionDevice_CreateAnimation(Comp, &RepeatAnim);
        ok(hr == S_OK, "CreateAnimation failed, hr %#lx\n", hr);
        if (HoldAnim && RepeatAnim)
        {
            IDCompositionVisual_SetOffsetY(VJump, 186.0f);
            IDCompositionAnimation_AddCubic(HoldAnim, 0.0, 60.0f, 0.0f, 0.0f, 0.0f);
            IDCompositionVisual_SetOffsetXAnimation(VAnim, HoldAnim);
            hr = IDCompositionDevice_Commit(Comp);
            ok(hr == S_OK, "Commit failed, hr %#lx\n", hr);
            IDCompositionDevice_WaitForCommitCompletion(Comp);
            ComposeFrame();
            Pixel = ScreenPixel(Host, 160, 205);
            ok(ColorNear(Pixel, 0, 255, 0, 32), "the ended animation lost its end value, got %#lx\n", Pixel);
            Pixel = ScreenPixel(Host, 80, 150);
            ok(ColorNear(Pixel, 0, 255, 0, 32), "the held value should be shown, got %#lx\n", Pixel);

            IDCompositionVisual_SetOffsetY(VAnim, 131.0f);
            IDCompositionAnimation_AddCubic(RepeatAnim, 0.0, 10.0f, 0.0f, 0.0f, 0.0f);
            IDCompositionAnimation_AddRepeat(RepeatAnim, 0.05, 0.05);
            IDCompositionAnimation_End(RepeatAnim, 0.10, 240.0f);
            IDCompositionVisual_SetOffsetXAnimation(VJump, RepeatAnim);
            hr = IDCompositionDevice_Commit(Comp);
            ok(hr == S_OK, "Commit failed, hr %#lx\n", hr);
            IDCompositionDevice_WaitForCommitCompletion(Comp);
            QueryPerformanceCounter(&Consumed);
            PumpPastAnimationEnd(&Consumed, 0.10);
            ComposeFrame();
            Pixel = ScreenPixel(Host, 80, 150);
            ok(ColorNear(Pixel, 0, 255, 0, 32), "the running animation lost its value, got %#lx\n", Pixel);
            Pixel = ScreenPixel(Host, 260, 205);
            ok(ColorNear(Pixel, 0, 255, 0, 32), "the repeated animation misses its end value, got %#lx\n", Pixel);

            IDCompositionVisual_SetOffsetX(VAnim, 100.0f);
            hr = IDCompositionDevice_Commit(Comp);
            ok(hr == S_OK, "Commit failed, hr %#lx\n", hr);
            IDCompositionDevice_WaitForCommitCompletion(Comp);
            ComposeFrame();
            Pixel = ScreenPixel(Host, 130, 150);
            ok(ColorNear(Pixel, 0, 255, 0, 32), "the static offset should replace the animation, got %#lx\n", Pixel);
            Pixel = ScreenPixel(Host, 80, 150);
            ok(ColorNear(Pixel, 0, 0, 240, 32), "the animation still runs, got %#lx\n", Pixel);
        }
        if (HoldAnim) IDCompositionAnimation_Release(HoldAnim);
        if (RepeatAnim) IDCompositionAnimation_Release(RepeatAnim);
    }

    {
        IDCompositionAnimation *ScaleAnim = NULL;
        hr = IDCompositionDevice_CreateAnimation(Comp, &ScaleAnim);
        ok(hr == S_OK, "CreateAnimation for Scale failed, hr %#lx\n", hr);
        if (SUCCEEDED(hr) && ScaleAnim)
        {
            IDCompositionAnimation_AddCubic(ScaleAnim, 0.0, 2.0f, -6.0f, 0.0f, 0.0f);
            IDCompositionAnimation_End(ScaleAnim, 0.25, 0.5f);
            hr = IDCompositionScaleTransform_SetScaleXAnimation(Scale, ScaleAnim);
            ok(hr == S_OK, "SetScaleXAnimation failed, hr %#lx\n", hr);
            hr = IDCompositionScaleTransform_SetScaleYAnimation(Scale, ScaleAnim);
            ok(hr == S_OK, "SetScaleYAnimation failed, hr %#lx\n", hr);
            hr = IDCompositionDevice_Commit(Comp);
            ok(hr == S_OK, "Scale animation Commit failed, hr %#lx\n", hr);
            IDCompositionDevice_WaitForCommitCompletion(Comp);
            Pump(450);

            {
                COLORREF ShrunkFar = WaitScreenColor(Host, 175, 75, 0, 0, 240, 32);
                COLORREF ShrunkNear = ScreenPixel(Host, 120, 20);
                ok(ColorNear(ShrunkNear, 0, 255, 0, 32), "Shrunk 0.5x visual near corner should be Green, got %#lx\n", ShrunkNear);
                ok(ColorNear(ShrunkFar, 0, 0, 240, 32), "Shrunk 0.5x visual far corner should now be Blue, got %#lx\n", ShrunkFar);
            }

            hr = IDCompositionScaleTransform_SetScaleX(Scale, 2.0f);
            ok(hr == S_OK, "Static SetScaleX override failed, hr %#lx\n", hr);
            hr = IDCompositionScaleTransform_SetScaleY(Scale, 2.0f);
            ok(hr == S_OK, "Static SetScaleY override failed, hr %#lx\n", hr);
            hr = IDCompositionDevice_Commit(Comp);
            ok(hr == S_OK, "Static override Commit failed, hr %#lx\n", hr);
            IDCompositionDevice_WaitForCommitCompletion(Comp);
            Pump(250);

            {
                COLORREF RestoredFar = WaitScreenColor(Host, 175, 75, 0, 255, 0, 32);
                ok(ColorNear(RestoredFar, 0, 255, 0, 32), "Static override 2x visual far corner should be Green again, got %#lx\n", RestoredFar);
            }
            IDCompositionAnimation_Release(ScaleAnim);
        }
    }

    {
        IDCompositionRotateTransform *Rot = NULL;
        IDCompositionTranslateTransform *Trans = NULL;
        IDCompositionTransform *GroupMembers[2];
        IDCompositionTransform *Group = NULL;
        IDCompositionAnimation *RotAnim = NULL;
        PROCESS_MEMORY_COUNTERS_EX MemBefore = {0}, MemAfter = {0};
        UINT Iter;

        hr = IDCompositionDevice_CreateRotateTransform(Comp, &Rot);
        if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateTranslateTransform(Comp, &Trans);
        if (SUCCEEDED(hr))
        {
            IDCompositionRotateTransform_SetCenterX(Rot, 20.0f);
            IDCompositionRotateTransform_SetCenterY(Rot, 20.0f);
            IDCompositionTranslateTransform_SetOffsetX(Trans, 0.0f);
            IDCompositionTranslateTransform_SetOffsetY(Trans, 0.0f);
            GroupMembers[0] = (IDCompositionTransform *)Rot;
            GroupMembers[1] = (IDCompositionTransform *)Trans;
            hr = IDCompositionDevice_CreateTransformGroup(Comp, GroupMembers, 2, &Group);
        }
        if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateAnimation(Comp, &RotAnim);
        ok(hr == S_OK, "Rotate/TransformGroup setup failed, hr %#lx\n", hr);
        if (SUCCEEDED(hr) && Rot && Trans && Group && RotAnim)
        {
            IDCompositionAnimation_AddCubic(RotAnim, 0.0, 0.0f, 180.0f, 0.0f, 0.0f);
            IDCompositionAnimation_End(RotAnim, 0.25, 45.0f);
            hr = IDCompositionRotateTransform_SetAngleAnimation(Rot, RotAnim);
            ok(hr == S_OK, "SetAngleAnimation failed, hr %#lx\n", hr);
            hr = IDCompositionVisual_SetTransformObject(VScale, Group);
            ok(hr == S_OK, "SetTransformObject(Group) failed, hr %#lx\n", hr);
            hr = IDCompositionDevice_Commit(Comp);
            ok(hr == S_OK, "Rotate animation Commit failed, hr %#lx\n", hr);
            IDCompositionDevice_WaitForCommitCompletion(Comp);
            Pump(450);

            {
                COLORREF RotCorner = WaitScreenColor(Host, 111, 11, 0, 0, 240, 32);
                COLORREF RotTopApex = WaitScreenColor(Host, 130, 6, 0, 255, 0, 32);
                ok(ColorNear(RotCorner, 0, 0, 240, 32), "45-deg rotated visual old corner should be Blue, got %#lx\n", RotCorner);
                ok(ColorNear(RotTopApex, 0, 255, 0, 32), "45-deg rotated visual diamond apex should be Green, got %#lx\n", RotTopApex);
            }

            hr = IDCompositionRotateTransform_SetAngle(Rot, 0.0f);
            ok(hr == S_OK, "Static SetAngle(0) override failed, hr %#lx\n", hr);
            IDCompositionTranslateTransform_SetOffsetY(Trans, 40.0f);
            IDCompositionDevice_Commit(Comp);
            IDCompositionDevice_WaitForCommitCompletion(Comp);
            Pump(250);
            {
                COLORREF ShiftedPx = WaitScreenColor(Host, 120, 65, 0, 255, 0, 32);
                ok(ColorNear(ShiftedPx, 0, 255, 0, 32), "Dynamic TransformGroup shifted visual should be Green, got %#lx\n", ShiftedPx);
            }

            IDCompositionTranslateTransform_SetOffsetX(Trans, 20.0f);
            IDCompositionTranslateTransform_SetOffsetY(Trans, 0.0f);
            hr = IDCompositionVisual_SetEffect(VEffect, (IDCompositionEffect *)Trans);
            ok(hr == S_OK, "SetEffect(transform) failed, hr %#lx\n", hr);
            IDCompositionDevice_Commit(Comp);
            IDCompositionDevice_WaitForCommitCompletion(Comp);
            Pump(250);
            {
                COLORREF FullRedShifted = WaitScreenColor(Host, 250, 50, 255, 0, 0, 32);
                COLORREF OldLeftEdge = WaitScreenColor(Host, 215, 50, 0, 0, 240, 32);
                ok(ColorNear(FullRedShifted, 255, 0, 0, 32), "SetEffect(transform) should clear old EffectGroup 0.5 opacity, got %#lx\n", FullRedShifted);
                ok(ColorNear(OldLeftEdge, 0, 0, 240, 32), "SetEffect(transform) should shift visual right by 20px, got %#lx\n", OldLeftEdge);
            }
            hr = IDCompositionVisual_SetEffect(VEffect, NULL);
            ok(hr == S_OK, "SetEffect(NULL) failed, hr %#lx\n", hr);
            IDCompositionDevice_Commit(Comp);
            IDCompositionDevice_WaitForCommitCompletion(Comp);
            Pump(200);
            {
                COLORREF RestoredLeftEdge = WaitScreenColor(Host, 215, 50, 255, 0, 0, 32);
                ok(ColorNear(RestoredLeftEdge, 255, 0, 0, 32), "SetEffect(NULL) should clear effect transform, got %#lx\n", RestoredLeftEdge);
            }

            MemBefore.cb = sizeof(MemBefore);
            GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&MemBefore, sizeof(MemBefore));
            for (Iter = 0; Iter < 64; ++Iter)
            {
                IDCompositionAnimation *LoopAnim = NULL;
                hr = IDCompositionDevice_CreateAnimation(Comp, &LoopAnim);
                if (FAILED(hr) || !LoopAnim)
                    break;
                IDCompositionAnimation_AddCubic(LoopAnim, 0.0, 0.0f, 90.0f, 0.0f, 0.0f);
                IDCompositionAnimation_End(LoopAnim, 0.20, 18.0f);
                hr = IDCompositionRotateTransform_SetAngleAnimation(Rot, LoopAnim);
                IDCompositionAnimation_Release(LoopAnim);
                if (FAILED(hr))
                    break;
                hr = IDCompositionDevice_Commit(Comp);
                if (FAILED(hr))
                    break;
            }
            IDCompositionDevice_WaitForCommitCompletion(Comp);
            MemAfter.cb = sizeof(MemAfter);
            GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&MemAfter, sizeof(MemAfter));
            ok(Iter == 64 && hr == S_OK, "Repeated animation rebind failed at iter %u, hr %#lx\n", Iter, hr);
            ok(MemAfter.PrivateUsage <= MemBefore.PrivateUsage + 4u * 1024u * 1024u,
               "Repeated animation rebind leaked private bytes: before=%luKB after=%luKB\n",
               (unsigned long)(MemBefore.PrivateUsage / 1024),
               (unsigned long)(MemAfter.PrivateUsage / 1024));
        }
        if (RotAnim) IDCompositionAnimation_Release(RotAnim);
        if (Group) IDCompositionTransform_Release(Group);
        if (Trans) IDCompositionTranslateTransform_Release(Trans);
        if (Rot) IDCompositionRotateTransform_Release(Rot);
    }

cleanup:
    if (Anim) IDCompositionAnimation_Release(Anim);
    if (JumpAnim) IDCompositionAnimation_Release(JumpAnim);
    if (Effect) IDCompositionEffectGroup_Release(Effect);
    if (Scale) IDCompositionScaleTransform_Release(Scale);
    if (Clip) IDCompositionRectangleClip_Release(Clip);
    if (VAnim) IDCompositionVisual_Release(VAnim);
    if (VJump) IDCompositionVisual_Release(VJump);
    if (VEffect) IDCompositionVisual_Release(VEffect);
    if (VScale) IDCompositionVisual_Release(VScale);
    if (VClip) IDCompositionVisual_Release(VClip);
    if (Root) IDCompositionVisual_Release(Root);
    if (Target) IDCompositionTarget_Release(Target);
    if (Comp) IDCompositionDevice_Release(Comp);
    if (GreenChain) IDXGISwapChain1_Release(GreenChain);
    if (RedChain) IDXGISwapChain1_Release(RedChain);
    if (Factory) IDXGIFactory2_Release(Factory);
    if (Adapter) IDXGIAdapter_Release(Adapter);
    if (DxgiDevice) IDXGIDevice_Release(DxgiDevice);
    if (Context) ID3D11DeviceContext_Release(Context);
    if (Device) ID3D11Device_Release(Device);
    if (Host) DestroyWindow(Host);
    if (Backdrop) DestroyWindow(Backdrop);
}

START_TEST(visual_tree_d3d12_composition)
{
    static const WCHAR HostClass[] = L"DCompD3D12Host";
    static const float Green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    WNDCLASSW Wc = {0};
    PD3D12CREATEDEVICE CreateD3d12;
    PCREATEDXGIFACTORY1 CreateFactory;
    PDCOMPOSITIONCREATEDEVICE CreateComposition;
    HMODULE D3d12, Dxgi, Dcomp;
    ID3D12Device *Dev12 = NULL;
    ID3D12CommandQueue *Queue = NULL;
    ID3D12CommandAllocator *Alloc = NULL;
    ID3D12GraphicsCommandList *CmdList = NULL;
    ID3D12DescriptorHeap *RtvHeap = NULL;
    ID3D12Resource *BackBuf = NULL;
    ID3D12Fence *Fence = NULL;
    HANDLE FenceEvent = NULL;
    IDXGIFactory2 *Factory = NULL;
    IDXGISwapChain1 *SwapChain = NULL;
    IDCompositionDevice *Comp = NULL;
    IDCompositionTarget *Target = NULL;
    IDCompositionVisual *Visual = NULL;
    HWND Host = NULL;
    HRESULT hr;

    D3d12 = LoadLibraryW(L"d3d12.dll");
    Dxgi = LoadLibraryW(L"dxgi.dll");
    Dcomp = LoadLibraryW(L"dcomp.dll");
    CreateD3d12 = D3d12 ? (PD3D12CREATEDEVICE)GetProcAddress(D3d12, "D3D12CreateDevice") : NULL;
    CreateFactory = Dxgi ? (PCREATEDXGIFACTORY1)GetProcAddress(Dxgi, "CreateDXGIFactory1") : NULL;
    CreateComposition = Dcomp ? (PDCOMPOSITIONCREATEDEVICE)GetProcAddress(Dcomp, "DCompositionCreateDevice") : NULL;
    if (!CreateD3d12 || !CreateFactory || !CreateComposition)
    {
        skip("d3d12, dxgi, or dcomp unavailable\n");
        return;
    }

    hr = CreateD3d12(NULL, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&Dev12);
    if (FAILED(hr))
    {
        skip("D3D12CreateDevice failed, hr %#lx\n", hr);
        return;
    }

    Wc.hInstance = GetModuleHandleW(NULL);
    Wc.lpfnWndProc = NoRedirProc;
    Wc.lpszClassName = HostClass;
    RegisterClassW(&Wc);

    Host = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP, HostClass, L"d3d12comp",
                           WS_POPUP | WS_VISIBLE, 120, 120, 160, 120, NULL, NULL, Wc.hInstance, NULL);
    ok(Host != NULL, "Host creation failed\n");
    if (!Host)
        goto cleanup;
    Pump(200);

    {
        D3D12_COMMAND_QUEUE_DESC QDesc = {D3D12_COMMAND_LIST_TYPE_DIRECT, 0, D3D12_COMMAND_QUEUE_FLAG_NONE, 0};
        hr = ID3D12Device_CreateCommandQueue(Dev12, &QDesc, &IID_ID3D12CommandQueue, (void **)&Queue);
        ok(hr == S_OK, "CreateCommandQueue failed, hr %#lx\n", hr);
    }
    if (SUCCEEDED(hr))
        hr = CreateFactory(&IID_IDXGIFactory2, (void **)&Factory);
    if (SUCCEEDED(hr))
    {
        DXGI_SWAP_CHAIN_DESC1 Desc = {0};
        Desc.Width = 96;
        Desc.Height = 64;
        Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        Desc.SampleDesc.Count = 1;
        Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        Desc.BufferCount = 2;
        Desc.Scaling = DXGI_SCALING_STRETCH;
        Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        Desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        hr = IDXGIFactory2_CreateSwapChainForComposition(Factory, (IUnknown *)Queue, &Desc, NULL, &SwapChain);
        ok(hr == S_OK, "D3D12 CreateSwapChainForComposition failed, hr %#lx\n", hr);
    }
    if (SUCCEEDED(hr))
        hr = ID3D12Device_CreateCommandAllocator(Dev12, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                 &IID_ID3D12CommandAllocator, (void **)&Alloc);
    if (SUCCEEDED(hr))
        hr = ID3D12Device_CreateCommandList(Dev12, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, Alloc, NULL,
                                            &IID_ID3D12GraphicsCommandList, (void **)&CmdList);
    if (SUCCEEDED(hr))
    {
        D3D12_DESCRIPTOR_HEAP_DESC HDesc = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        hr = ID3D12Device_CreateDescriptorHeap(Dev12, &HDesc, &IID_ID3D12DescriptorHeap, (void **)&RtvHeap);
    }
    if (SUCCEEDED(hr))
        hr = IDXGISwapChain1_GetBuffer(SwapChain, 0, &IID_ID3D12Resource, (void **)&BackBuf);
    if (SUCCEEDED(hr))
        hr = ID3D12Device_CreateFence(Dev12, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&Fence);
    if (SUCCEEDED(hr))
    {
        D3D12_CPU_DESCRIPTOR_HANDLE RtvHandle;
        D3D12_RESOURCE_BARRIER Barrier = {0};
        ID3D12CommandList *Lists[1];

        RtvHandle = ID3D12DescriptorHeap_GetCPUDescriptorHandleForHeapStart(RtvHeap);
        ID3D12Device_CreateRenderTargetView(Dev12, BackBuf, NULL, RtvHandle);

        Barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        Barrier.Transition.pResource = BackBuf;
        Barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        Barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
        Barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        ID3D12GraphicsCommandList_ResourceBarrier(CmdList, 1, &Barrier);
        ID3D12GraphicsCommandList_ClearRenderTargetView(CmdList, RtvHandle, Green, 0, NULL);
        Barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        Barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
        ID3D12GraphicsCommandList_ResourceBarrier(CmdList, 1, &Barrier);
        hr = ID3D12GraphicsCommandList_Close(CmdList);
        if (SUCCEEDED(hr))
        {
            Lists[0] = (ID3D12CommandList *)CmdList;
            ID3D12CommandQueue_ExecuteCommandLists(Queue, 1, Lists);
            FenceEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
            ID3D12CommandQueue_Signal(Queue, Fence, 1);
            if (FenceEvent && ID3D12Fence_GetCompletedValue(Fence) < 1)
            {
                ID3D12Fence_SetEventOnCompletion(Fence, 1, FenceEvent);
                WaitForSingleObject(FenceEvent, 5000);
            }
            hr = IDXGISwapChain1_Present(SwapChain, 0, 0);
            ok(hr == S_OK, "D3D12 composition Present failed, hr %#lx\n", hr);
        }
    }

    if (SUCCEEDED(hr))
        hr = CreateComposition(NULL, &IID_IDCompositionDevice, (void **)&Comp);
    if (SUCCEEDED(hr))
        hr = IDCompositionDevice_CreateTargetForHwnd(Comp, Host, TRUE, &Target);
    if (SUCCEEDED(hr))
        hr = IDCompositionDevice_CreateVisual(Comp, &Visual);
    if (SUCCEEDED(hr))
    {
        IDCompositionVisual_SetContent(Visual, (IUnknown *)SwapChain);
        IDCompositionVisual_SetOffsetX(Visual, 16.0f);
        IDCompositionVisual_SetOffsetY(Visual, 16.0f);
        IDCompositionTarget_SetRoot(Target, Visual);
        hr = IDCompositionDevice_Commit(Comp);
        ok(hr == S_OK, "D3D12 DComp Commit failed, hr %#lx\n", hr);
        IDCompositionDevice_WaitForCommitCompletion(Comp);
        Pump(350);
        {
            COLORREF Px = ScreenPixel(Host, 64, 48);
            ok(ColorNear(Px, 0, 255, 0, 32), "D3D12 composition visual pixel = %#lx\n", Px);
        }
    }

cleanup:
    if (Visual) IDCompositionVisual_Release(Visual);
    if (Target) IDCompositionTarget_Release(Target);
    if (Comp) IDCompositionDevice_Release(Comp);
    if (FenceEvent) CloseHandle(FenceEvent);
    if (Fence) ID3D12Fence_Release(Fence);
    if (BackBuf) ID3D12Resource_Release(BackBuf);
    if (RtvHeap) ID3D12DescriptorHeap_Release(RtvHeap);
    if (CmdList) ID3D12GraphicsCommandList_Release(CmdList);
    if (Alloc) ID3D12CommandAllocator_Release(Alloc);
    if (SwapChain) IDXGISwapChain1_Release(SwapChain);
    if (Factory) IDXGIFactory2_Release(Factory);
    if (Queue) ID3D12CommandQueue_Release(Queue);
    if (Dev12) ID3D12Device_Release(Dev12);
    if (Host) DestroyWindow(Host);
}

static void SetUniformRoundedClip(IDCompositionRectangleClip *Clip, float L, float T, float R, float B, float Radius)
{
    IDCompositionRectangleClip_SetLeft(Clip, L);
    IDCompositionRectangleClip_SetTop(Clip, T);
    IDCompositionRectangleClip_SetRight(Clip, R);
    IDCompositionRectangleClip_SetBottom(Clip, B);
    IDCompositionRectangleClip_SetTopLeftRadiusX(Clip, Radius);
    IDCompositionRectangleClip_SetTopLeftRadiusY(Clip, Radius);
    IDCompositionRectangleClip_SetTopRightRadiusX(Clip, Radius);
    IDCompositionRectangleClip_SetTopRightRadiusY(Clip, Radius);
    IDCompositionRectangleClip_SetBottomLeftRadiusX(Clip, Radius);
    IDCompositionRectangleClip_SetBottomLeftRadiusY(Clip, Radius);
    IDCompositionRectangleClip_SetBottomRightRadiusX(Clip, Radius);
    IDCompositionRectangleClip_SetBottomRightRadiusY(Clip, Radius);
}

START_TEST(visual_tree_nested_and_3d_clips)
{
    static const WCHAR BackdropClass[] = L"DCompNestedClipBackdrop";
    static const WCHAR HostClass[] = L"DCompNestedClipHost";
    static const float Red[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    static const float Green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    WNDCLASSW Wc = {0};
    PD3D11CREATEDEVICE CreateDevice;
    PDCOMPOSITIONCREATEDEVICE CreateComposition;
    HMODULE D3d11, Dcomp;
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    IDXGIDevice *DxgiDevice = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIFactory2 *Factory = NULL;
    IDXGISwapChain1 *RedChain = NULL, *GreenChain = NULL, *PerspChain = NULL;
    IDCompositionDevice *Comp = NULL;
    IDCompositionTarget *Target = NULL;
    IDCompositionVisual *Root = NULL;
    IDCompositionVisual *VParent = NULL, *VChild = NULL;
    IDCompositionVisual *VGGrand = NULL, *VGParent = NULL, *VGChild = NULL;
    IDCompositionVisual *VPersp = NULL;
    IDCompositionRectangleClip *ClipParent = NULL, *ClipChild = NULL;
    IDCompositionRectangleClip *ClipG0 = NULL, *ClipG1 = NULL, *ClipG2 = NULL;
    IDCompositionRectangleClip *ClipPersp = NULL;
    IDCompositionMatrixTransform3D *Mat3D = NULL;
    HWND Backdrop = NULL, Host = NULL;
    HRESULT hr;

    D3d11 = LoadLibraryW(L"d3d11.dll");
    Dcomp = LoadLibraryW(L"dcomp.dll");
    CreateDevice = D3d11 ? (PD3D11CREATEDEVICE)GetProcAddress(D3d11, "D3D11CreateDevice") : NULL;
    CreateComposition = Dcomp ? (PDCOMPOSITIONCREATEDEVICE)GetProcAddress(Dcomp, "DCompositionCreateDevice") : NULL;
    if (!CreateDevice || !CreateComposition)
    {
        skip("d3d11 or dcomp unavailable\n");
        return;
    }

    Wc.hInstance = GetModuleHandleW(NULL);
    Wc.lpfnWndProc = SolidBackdropProc;
    Wc.lpszClassName = BackdropClass;
    RegisterClassW(&Wc);
    Wc.lpfnWndProc = NoRedirProc;
    Wc.lpszClassName = HostClass;
    RegisterClassW(&Wc);

    Backdrop = CreateWindowExW(WS_EX_TOPMOST, BackdropClass, L"backdrop_nc", WS_POPUP | WS_VISIBLE,
                               80, 80, 340, 240, NULL, NULL, Wc.hInstance, NULL);
    Host = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP, HostClass, L"host_nc", WS_POPUP | WS_VISIBLE,
                           80, 80, 340, 240, NULL, NULL, Wc.hInstance, NULL);
    ok(Backdrop != NULL && Host != NULL, "window creation failed\n");
    if (!Backdrop || !Host)
        goto cleanup;

    InvalidateRect(Backdrop, NULL, TRUE);
    UpdateWindow(Backdrop);
    SetWindowPos(Host, HWND_TOPMOST, 80, 80, 340, 240, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    Pump(250);

    hr = CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                      D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(hr))
    {
        skip("D3D11CreateDevice failed, hr %#lx\n", hr);
        goto cleanup;
    }
    hr = ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&DxgiDevice);
    if (SUCCEEDED(hr)) hr = IDXGIDevice_GetAdapter(DxgiDevice, &Adapter);
    if (SUCCEEDED(hr)) hr = IDXGIAdapter_GetParent(Adapter, &IID_IDXGIFactory2, (void **)&Factory);
    if (FAILED(hr))
        goto cleanup;

    hr = CreateCompSwapChain(Factory, Device, Context, 120, 120, Red, &RedChain);
    if (SUCCEEDED(hr)) hr = CreateCompSwapChain(Factory, Device, Context, 120, 120, Green, &GreenChain);
    if (SUCCEEDED(hr)) hr = CreateCompSwapChain(Factory, Device, Context, 100, 80, Green, &PerspChain);
    ok(hr == S_OK, "swapchain creation failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto cleanup;

    hr = CreateComposition(DxgiDevice, &IID_IDCompositionDevice, (void **)&Comp);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateTargetForHwnd(Comp, Host, TRUE, &Target);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &Root);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &VParent);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &VChild);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &VGGrand);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &VGParent);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &VGChild);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &VPersp);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateRectangleClip(Comp, &ClipParent);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateRectangleClip(Comp, &ClipChild);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateRectangleClip(Comp, &ClipG0);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateRectangleClip(Comp, &ClipG1);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateRectangleClip(Comp, &ClipG2);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateRectangleClip(Comp, &ClipPersp);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateMatrixTransform3D(Comp, &Mat3D);
    ok(hr == S_OK, "DComp object creation failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto cleanup;

    SetUniformRoundedClip(ClipParent, 0.0f, 0.0f, 100.0f, 100.0f, 36.0f);
    IDCompositionVisual_SetOffsetX(VParent, 16.0f);
    IDCompositionVisual_SetOffsetY(VParent, 16.0f);
    IDCompositionVisual_SetClipObject(VParent, (IDCompositionClip *)ClipParent);

    SetUniformRoundedClip(ClipChild, 0.0f, 0.0f, 100.0f, 100.0f, 36.0f);
    IDCompositionVisual_SetOffsetX(VChild, 20.0f);
    IDCompositionVisual_SetOffsetY(VChild, 20.0f);
    IDCompositionVisual_SetClipObject(VChild, (IDCompositionClip *)ClipChild);
    IDCompositionVisual_SetContent(VChild, (IUnknown *)RedChain);
    IDCompositionVisual_AddVisual(VParent, VChild, FALSE, NULL);

    SetUniformRoundedClip(ClipG0, 0.0f, 0.0f, 96.0f, 96.0f, 32.0f);
    IDCompositionVisual_SetOffsetX(VGGrand, 180.0f);
    IDCompositionVisual_SetOffsetY(VGGrand, 10.0f);
    IDCompositionVisual_SetClipObject(VGGrand, (IDCompositionClip *)ClipG0);

    SetUniformRoundedClip(ClipG1, 0.0f, 0.0f, 96.0f, 96.0f, 32.0f);
    IDCompositionVisual_SetOffsetX(VGParent, 12.0f);
    IDCompositionVisual_SetOffsetY(VGParent, 0.0f);
    IDCompositionVisual_SetClipObject(VGParent, (IDCompositionClip *)ClipG1);
    IDCompositionVisual_AddVisual(VGGrand, VGParent, FALSE, NULL);

    SetUniformRoundedClip(ClipG2, 0.0f, 0.0f, 96.0f, 96.0f, 32.0f);
    IDCompositionVisual_SetOffsetX(VGChild, 0.0f);
    IDCompositionVisual_SetOffsetY(VGChild, 12.0f);
    IDCompositionVisual_SetClipObject(VGChild, (IDCompositionClip *)ClipG2);
    IDCompositionVisual_SetContent(VGChild, (IUnknown *)GreenChain);
    IDCompositionVisual_AddVisual(VGParent, VGChild, FALSE, NULL);

    {
        D3DMATRIX Persp;
        ZeroMemory(&Persp, sizeof(Persp));
        Persp.m[0][0] = 1.0f;
        Persp.m[0][1] = 0.40f;
        Persp.m[0][3] = 0.01f;
        Persp.m[1][1] = 1.0f;
        Persp.m[2][2] = 1.0f;
        Persp.m[3][3] = 1.0f;
        hr = IDCompositionMatrixTransform3D_SetMatrix(Mat3D, &Persp);
        ok(hr == S_OK, "SetMatrix(Persp) failed, hr %#lx\n", hr);
    }
    SetUniformRoundedClip(ClipPersp, 0.0f, 0.0f, 100.0f, 80.0f, 28.0f);
    IDCompositionVisual_SetOffsetX(VPersp, 160.0f);
    IDCompositionVisual_SetOffsetY(VPersp, 130.0f);
    IDCompositionVisual_SetEffect(VPersp, (IDCompositionEffect *)Mat3D);
    IDCompositionVisual_SetClipObject(VPersp, (IDCompositionClip *)ClipPersp);
    IDCompositionVisual_SetContent(VPersp, (IUnknown *)PerspChain);

    IDCompositionVisual_AddVisual(Root, VParent, FALSE, NULL);
    IDCompositionVisual_AddVisual(Root, VGGrand, TRUE, VParent);
    IDCompositionVisual_AddVisual(Root, VPersp, TRUE, VGGrand);
    IDCompositionTarget_SetRoot(Target, Root);

    hr = IDCompositionDevice_Commit(Comp);
    ok(hr == S_OK, "Commit failed, hr %#lx\n", hr);
    hr = IDCompositionDevice_WaitForCommitCompletion(Comp);
    ok(hr == S_OK, "WaitForCommitCompletion failed, hr %#lx\n", hr);
    Pump(350);

    {
        COLORREF NestedCenter = ScreenPixel(Host, 76, 76);
        COLORREF ChildRoundOut = ScreenPixel(Host, 40, 40);
        COLORREF ParentRoundOut = ScreenPixel(Host, 112, 112);

        ok(ColorNear(NestedCenter, 255, 0, 0, 32), "2-level nested clip center should be Red, got %#lx\n", NestedCenter);
        ok(ColorNear(ChildRoundOut, 0, 0, 240, 32), "2-level child rounded corner should clip to Blue, got %#lx\n", ChildRoundOut);
        ok(ColorNear(ParentRoundOut, 0, 0, 240, 32), "2-level parent rounded corner must stay clipped to Blue, got %#lx\n", ParentRoundOut);
    }
    {
        COLORREF TripleCenter = ScreenPixel(Host, 234, 64);
        COLORREF TripleChildTopLeft = ScreenPixel(Host, 196, 26);
        COLORREF TripleGrandBottomRight = ScreenPixel(Host, 272, 102);

        ok(ColorNear(TripleCenter, 0, 255, 0, 32), "3-level nested clip center should be Green, got %#lx\n", TripleCenter);
        ok(ColorNear(TripleChildTopLeft, 0, 0, 240, 32), "3-level inner rounded corner should clip to Blue, got %#lx\n", TripleChildTopLeft);
        ok(ColorNear(TripleGrandBottomRight, 0, 0, 240, 32), "3-level outer rounded corner should clip to Blue, got %#lx\n", TripleGrandBottomRight);
    }
    {
        COLORREF PerspCenter = ScreenPixel(Host, 195, 170);
        COLORREF PerspOutsideTop = ScreenPixel(Host, 204, 140);
        COLORREF PerspRoundCorner = ScreenPixel(Host, 208, 152);

        ok(ColorNear(PerspCenter, 0, 255, 0, 32), "3D perspective trapezoid center should be Green, got %#lx\n", PerspCenter);
        ok(ColorNear(PerspOutsideTop, 0, 0, 240, 32), "3D perspective foreshortened top outside trapezoid should be Blue, got %#lx\n", PerspOutsideTop);
        ok(ColorNear(PerspRoundCorner, 0, 0, 240, 32), "3D perspective right rounded corner should clip to Blue, got %#lx\n", PerspRoundCorner);
    }

cleanup:
    if (Mat3D) IDCompositionMatrixTransform3D_Release(Mat3D);
    if (ClipPersp) IDCompositionRectangleClip_Release(ClipPersp);
    if (ClipG2) IDCompositionRectangleClip_Release(ClipG2);
    if (ClipG1) IDCompositionRectangleClip_Release(ClipG1);
    if (ClipG0) IDCompositionRectangleClip_Release(ClipG0);
    if (ClipChild) IDCompositionRectangleClip_Release(ClipChild);
    if (ClipParent) IDCompositionRectangleClip_Release(ClipParent);
    if (VPersp) IDCompositionVisual_Release(VPersp);
    if (VGChild) IDCompositionVisual_Release(VGChild);
    if (VGParent) IDCompositionVisual_Release(VGParent);
    if (VGGrand) IDCompositionVisual_Release(VGGrand);
    if (VChild) IDCompositionVisual_Release(VChild);
    if (VParent) IDCompositionVisual_Release(VParent);
    if (Root) IDCompositionVisual_Release(Root);
    if (Target) IDCompositionTarget_Release(Target);
    if (Comp) IDCompositionDevice_Release(Comp);
    if (PerspChain) IDXGISwapChain1_Release(PerspChain);
    if (GreenChain) IDXGISwapChain1_Release(GreenChain);
    if (RedChain) IDXGISwapChain1_Release(RedChain);
    if (Factory) IDXGIFactory2_Release(Factory);
    if (Adapter) IDXGIAdapter_Release(Adapter);
    if (DxgiDevice) IDXGIDevice_Release(DxgiDevice);
    if (Context) ID3D11DeviceContext_Release(Context);
    if (Device) ID3D11Device_Release(Device);
    if (Host) DestroyWindow(Host);
    if (Backdrop) DestroyWindow(Backdrop);
}

START_TEST(visual_tree_cross_adapter_warp)
{
    static const WCHAR BackdropClass[] = L"DCompWarpBackdrop";
    static const WCHAR HostClass[] = L"DCompWarpHost";
    static const float Magenta[4] = {1.0f, 0.0f, 1.0f, 1.0f};
    WNDCLASSW Wc = {0};
    PD3D11CREATEDEVICE CreateDevice;
    PCREATEDXGIFACTORY1 CreateFactory;
    PDCOMPOSITIONCREATEDEVICE CreateComposition;
    HMODULE D3d11, Dxgi, Dcomp;
    IDXGIFactory4 *Factory4 = NULL;
    IDXGIAdapter *WarpAdapter = NULL;
    ID3D11Device *WarpDev = NULL;
    ID3D11DeviceContext *WarpCtx = NULL;
    IDXGISwapChain1 *WarpChain = NULL;
    IDCompositionDevice *Comp = NULL;
    IDCompositionTarget *Target = NULL;
    IDCompositionVisual *Visual = NULL;
    HWND Backdrop = NULL, Host = NULL;
    HRESULT hr;

    D3d11 = LoadLibraryW(L"d3d11.dll");
    Dxgi = LoadLibraryW(L"dxgi.dll");
    Dcomp = LoadLibraryW(L"dcomp.dll");
    CreateDevice = D3d11 ? (PD3D11CREATEDEVICE)GetProcAddress(D3d11, "D3D11CreateDevice") : NULL;
    CreateFactory = Dxgi ? (PCREATEDXGIFACTORY1)GetProcAddress(Dxgi, "CreateDXGIFactory1") : NULL;
    CreateComposition = Dcomp ? (PDCOMPOSITIONCREATEDEVICE)GetProcAddress(Dcomp, "DCompositionCreateDevice") : NULL;
    if (!CreateDevice || !CreateFactory || !CreateComposition)
    {
        skip("d3d11, dxgi, or dcomp unavailable\n");
        return;
    }

    hr = CreateFactory(&IID_IDXGIFactory4, (void **)&Factory4);
    if (SUCCEEDED(hr))
        hr = IDXGIFactory4_EnumWarpAdapter(Factory4, &IID_IDXGIAdapter, (void **)&WarpAdapter);
    if (FAILED(hr) || !WarpAdapter)
    {
        skip("EnumWarpAdapter unavailable, hr %#lx\n", hr);
        goto cleanup;
    }

    hr = CreateDevice(WarpAdapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                      NULL, 0, D3D11_SDK_VERSION, &WarpDev, NULL, &WarpCtx);
    ok(hr == S_OK, "D3D11CreateDevice(WarpAdapter) failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto cleanup;

    Wc.hInstance = GetModuleHandleW(NULL);
    Wc.lpfnWndProc = SolidBackdropProc;
    Wc.lpszClassName = BackdropClass;
    RegisterClassW(&Wc);
    Wc.lpfnWndProc = NoRedirProc;
    Wc.lpszClassName = HostClass;
    RegisterClassW(&Wc);

    Backdrop = CreateWindowExW(WS_EX_TOPMOST, BackdropClass, L"backdrop_warp", WS_POPUP | WS_VISIBLE,
                               100, 100, 180, 140, NULL, NULL, Wc.hInstance, NULL);
    Host = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP, HostClass, L"host_warp", WS_POPUP | WS_VISIBLE,
                           100, 100, 180, 140, NULL, NULL, Wc.hInstance, NULL);
    ok(Backdrop != NULL && Host != NULL, "window creation failed\n");
    if (!Backdrop || !Host)
        goto cleanup;

    InvalidateRect(Backdrop, NULL, TRUE);
    UpdateWindow(Backdrop);
    SetWindowPos(Host, HWND_TOPMOST, 100, 100, 180, 140, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    Pump(250);

    hr = CreateCompSwapChain((IDXGIFactory2 *)Factory4, WarpDev, WarpCtx, 96, 72, Magenta, &WarpChain);
    ok(hr == S_OK, "WARP CreateCompSwapChain failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto cleanup;

    hr = CreateComposition(NULL, &IID_IDCompositionDevice, (void **)&Comp);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateTargetForHwnd(Comp, Host, TRUE, &Target);
    if (SUCCEEDED(hr)) hr = IDCompositionDevice_CreateVisual(Comp, &Visual);
    ok(hr == S_OK, "DComp target/visual creation failed, hr %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        IDCompositionVisual_SetContent(Visual, (IUnknown *)WarpChain);
        IDCompositionVisual_SetOffsetX(Visual, 20.0f);
        IDCompositionVisual_SetOffsetY(Visual, 20.0f);
        IDCompositionTarget_SetRoot(Target, Visual);
        hr = IDCompositionDevice_Commit(Comp);
        ok(hr == S_OK, "Cross-adapter DComp Commit failed, hr %#lx\n", hr);
        IDCompositionDevice_WaitForCommitCompletion(Comp);
        Pump(350);
        {
            COLORREF Inside = ScreenPixel(Host, 60, 50);
            COLORREF Outside = ScreenPixel(Host, 150, 50);
            ok(ColorNear(Inside, 255, 0, 255, 32), "Cross-adapter WARP DComp pixel should be Magenta, got %#lx\n", Inside);
            ok(ColorNear(Outside, 0, 0, 240, 32), "Uncovered pixel outside WARP visual should be Blue, got %#lx\n", Outside);
        }
    }

cleanup:
    if (Visual) IDCompositionVisual_Release(Visual);
    if (Target) IDCompositionTarget_Release(Target);
    if (Comp) IDCompositionDevice_Release(Comp);
    if (WarpChain) IDXGISwapChain1_Release(WarpChain);
    if (WarpCtx) ID3D11DeviceContext_Release(WarpCtx);
    if (WarpDev) ID3D11Device_Release(WarpDev);
    if (WarpAdapter) IDXGIAdapter_Release(WarpAdapter);
    if (Factory4) IDXGIFactory4_Release(Factory4);
    if (Host) DestroyWindow(Host);
    if (Backdrop) DestroyWindow(Backdrop);
}
