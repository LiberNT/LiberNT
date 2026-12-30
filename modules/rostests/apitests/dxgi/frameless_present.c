/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that flip swap chains of frameless and layered windows reach the screen
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>

static UINT PaintCount;
static RECT PaintRect;

static LRESULT CALLBACK
FramelessProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_NCCALCSIZE && WParam)
        return 0;
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;

        if (BeginPaint(Window, &Paint))
        {
            PaintCount++;
            UnionRect(&PaintRect, &PaintRect, &Paint.rcPaint);
            EndPaint(Window, &Paint);
        }
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static RECT
VisibleClient(HWND Window)
{
    MONITORINFO Monitor = { sizeof(Monitor) };
    RECT Client;

    GetClientRect(Window, &Client);
    if (IsZoomed(Window))
    {
        ok(GetMonitorInfoW(MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST), &Monitor),
           "GetMonitorInfo: %lu\n", GetLastError());
        MapWindowPoints(NULL, Window, (POINT *)&Monitor.rcMonitor, 2);
        IntersectRect(&Client, &Client, &Monitor.rcMonitor);
    }
    return Client;
}

static void
ShowAndCheckPaint(const char *Name, HWND Window, int Show)
{
    RECT Client;

    PaintCount = 0;
    SetRectEmpty(&PaintRect);
    ShowWindow(Window, Show);
    UpdateWindow(Window);
    Client = VisibleClient(Window);
    ok(PaintCount != 0, "%s: no WM_PAINT after ShowWindow and UpdateWindow\n", Name);
    ok(EqualRect(&PaintRect, &Client), "%s: painted (%ld,%ld,%ld,%ld), expected (%ld,%ld,%ld,%ld)\n", Name,
       PaintRect.left, PaintRect.top, PaintRect.right, PaintRect.bottom, Client.left, Client.top, Client.right,
       Client.bottom);
}

static BOOL
ScreenColorNear(HDC Screen, POINT Point, COLORREF Expected, COLORREF *Actual)
{
    COLORREF Pixel = GetPixel(Screen, Point.x, Point.y);
    *Actual = Pixel;
    return Pixel != CLR_INVALID &&
           abs((int)GetRValue(Pixel) - (int)GetRValue(Expected)) <= 8 &&
           abs((int)GetGValue(Pixel) - (int)GetGValue(Expected)) <= 8 &&
           abs((int)GetBValue(Pixel) - (int)GetBValue(Expected)) <= 8;
}

static BOOL
WaitForScreenColor(HDC Screen, POINT Point, COLORREF Expected, COLORREF *Actual)
{
    DWORD Start = GetTickCount();
    MSG Msg;
    do
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
        if (ScreenColorNear(Screen, Point, Expected, Actual))
            return TRUE;
        Sleep(10);
    } while (GetTickCount() - Start < 2000);
    return FALSE;
}

static void
PresentAndCheck(const char *Name, ID3D11Device *Device, ID3D11DeviceContext *Context, IDXGIFactory2 *Factory,
                HWND Window, const FLOAT Color[4], COLORREF Expected)
{
    IDXGISwapChain1 *Chain = NULL;
    ID3D11Texture2D *Buffer = NULL;
    ID3D11RenderTargetView *View = NULL;
    DXGI_SWAP_CHAIN_DESC1 Desc = { 0 };
    COLORREF Actual = CLR_INVALID;
    RECT Client;
    POINT Point;
    HDC Screen;
    HRESULT Hr;

    GetClientRect(Window, &Client);
    Desc.Width = Client.right - Client.left;
    Desc.Height = Client.bottom - Client.top;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.Scaling = DXGI_SCALING_STRETCH;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    Hr = IDXGIFactory2_CreateSwapChainForHwnd(Factory, (IUnknown *)Device, Window, &Desc, NULL, NULL, &Chain);
    ok(Hr == S_OK && Chain, "%s: CreateSwapChainForHwnd: %#lx\n", Name, Hr);
    if (!Chain)
        return;
    Hr = IDXGISwapChain1_GetBuffer(Chain, 0, &IID_ID3D11Texture2D, (void **)&Buffer);
    ok(Hr == S_OK && Buffer, "%s: GetBuffer: %#lx\n", Name, Hr);
    if (Buffer)
        Hr = ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Buffer, NULL, &View);
    ok(Hr == S_OK && View, "%s: CreateRenderTargetView: %#lx\n", Name, Hr);
    if (View)
    {
        ID3D11DeviceContext_OMSetRenderTargets(Context, 1, &View, NULL);
        ID3D11DeviceContext_ClearRenderTargetView(Context, View, Color);
        Hr = IDXGISwapChain1_Present(Chain, 1, 0);
        ok(Hr == S_OK, "%s: Present: %#lx\n", Name, Hr);

        Point.x = (Client.left + Client.right) / 2;
        Point.y = (Client.top + Client.bottom) / 2;
        ClientToScreen(Window, &Point);
        Screen = GetDC(NULL);
        ok(WaitForScreenColor(Screen, Point, Expected, &Actual),
           "%s: the presented frame is not on screen at (%ld,%ld): 0x%06lx\n", Name, Point.x, Point.y, Actual);
        ReleaseDC(NULL, Screen);
        ID3D11DeviceContext_OMSetRenderTargets(Context, 0, NULL, NULL);
        ID3D11RenderTargetView_Release(View);
    }
    if (Buffer)
        ID3D11Texture2D_Release(Buffer);
    IDXGISwapChain1_Release(Chain);
}

typedef HRESULT (WINAPI *CREATE_COMPOSITION)(IDXGIDevice *, REFIID, void **);
typedef HRESULT (WINAPI *CREATE_DEVICE)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL *, UINT,
                                        UINT, ID3D11Device **, D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);

static void
ComposeAndCheck(const char *Name, CREATE_COMPOSITION CreateComposition, ID3D11Device *Device,
                ID3D11DeviceContext *Context, IDXGIFactory2 *Factory, HWND Window, const FLOAT Color[4],
                COLORREF Expected)
{
    IDCompositionDevice *Composition = NULL;
    IDCompositionTarget *Target = NULL;
    IDCompositionVisual *Visual = NULL;
    IDXGISwapChain1 *Chain = NULL;
    ID3D11Texture2D *Buffer = NULL;
    ID3D11RenderTargetView *View = NULL;
    DXGI_SWAP_CHAIN_DESC1 Desc = { 0 };
    COLORREF Actual = CLR_INVALID;
    RECT Client;
    POINT Point;
    HDC Screen;
    HRESULT Hr;

    GetClientRect(Window, &Client);
    Hr = CreateComposition(NULL, &IID_IDCompositionDevice, (void **)&Composition);
    ok(Hr == S_OK && Composition, "%s: DCompositionCreateDevice(NULL): %#lx\n", Name, Hr);
    if (!Composition)
        return;
    Hr = IDCompositionDevice_CreateTargetForHwnd(Composition, Window, TRUE, &Target);
    ok(Hr == S_OK && Target, "%s: CreateTargetForHwnd: %#lx\n", Name, Hr);
    Hr = IDCompositionDevice_CreateVisual(Composition, &Visual);
    ok(Hr == S_OK && Visual, "%s: CreateVisual: %#lx\n", Name, Hr);
    Desc.Width = Client.right - Client.left;
    Desc.Height = Client.bottom - Client.top;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.Scaling = DXGI_SCALING_STRETCH;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    Desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    Hr = IDXGIFactory2_CreateSwapChainForComposition(Factory, (IUnknown *)Device, &Desc, NULL, &Chain);
    ok(Hr == S_OK && Chain, "%s: CreateSwapChainForComposition: %#lx\n", Name, Hr);
    if (Target && Visual && Chain)
    {
        Hr = IDCompositionVisual_SetContent(Visual, (IUnknown *)Chain);
        ok(Hr == S_OK, "%s: SetContent: %#lx\n", Name, Hr);
        Hr = IDCompositionTarget_SetRoot(Target, Visual);
        ok(Hr == S_OK, "%s: SetRoot: %#lx\n", Name, Hr);
        Hr = IDCompositionDevice_Commit(Composition);
        ok(Hr == S_OK, "%s: Commit: %#lx\n", Name, Hr);
        Hr = IDXGISwapChain1_GetBuffer(Chain, 0, &IID_ID3D11Texture2D, (void **)&Buffer);
        ok(Hr == S_OK && Buffer, "%s: GetBuffer: %#lx\n", Name, Hr);
        if (Buffer)
            Hr = ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Buffer, NULL, &View);
        ok(Hr == S_OK && View, "%s: CreateRenderTargetView: %#lx\n", Name, Hr);
        if (View)
        {
            ID3D11DeviceContext_OMSetRenderTargets(Context, 1, &View, NULL);
            ID3D11DeviceContext_ClearRenderTargetView(Context, View, Color);
            Hr = IDXGISwapChain1_Present(Chain, 1, 0);
            ok(Hr == S_OK, "%s: Present: %#lx\n", Name, Hr);
            Point.x = (Client.left + Client.right) / 2;
            Point.y = (Client.top + Client.bottom) / 2;
            ClientToScreen(Window, &Point);
            Screen = GetDC(NULL);
            ok(WaitForScreenColor(Screen, Point, Expected, &Actual),
               "%s: the composed frame is not on screen at (%ld,%ld): 0x%06lx\n", Name, Point.x, Point.y, Actual);
            ReleaseDC(NULL, Screen);
            ID3D11DeviceContext_OMSetRenderTargets(Context, 0, NULL, NULL);
            ID3D11RenderTargetView_Release(View);
        }
        if (Buffer)
            ID3D11Texture2D_Release(Buffer);
        IDCompositionVisual_SetContent(Visual, NULL);
        IDCompositionTarget_SetRoot(Target, NULL);
        IDCompositionDevice_Commit(Composition);
    }
    if (Chain)
        IDXGISwapChain1_Release(Chain);
    if (Visual)
        IDCompositionVisual_Release(Visual);
    if (Target)
        IDCompositionTarget_Release(Target);
    IDCompositionDevice_Release(Composition);
}

static BOOL
ClearAndPresent(const char *Name, ID3D11Device *Device, ID3D11DeviceContext *Context, IDXGISwapChain2 *Chain,
                const FLOAT Color[4])
{
    ID3D11Texture2D *Buffer = NULL;
    ID3D11RenderTargetView *View = NULL;
    HRESULT Hr;

    Hr = IDXGISwapChain2_GetBuffer(Chain, 0, &IID_ID3D11Texture2D, (void **)&Buffer);
    ok(Hr == S_OK && Buffer, "%s: GetBuffer: %#lx\n", Name, Hr);
    if (!Buffer)
        return FALSE;
    Hr = ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Buffer, NULL, &View);
    ok(Hr == S_OK && View, "%s: CreateRenderTargetView: %#lx\n", Name, Hr);
    ID3D11Texture2D_Release(Buffer);
    if (!View)
        return FALSE;
    ID3D11DeviceContext_OMSetRenderTargets(Context, 1, &View, NULL);
    ID3D11DeviceContext_ClearRenderTargetView(Context, View, Color);
    ID3D11DeviceContext_OMSetRenderTargets(Context, 0, NULL, NULL);
    ID3D11RenderTargetView_Release(View);
    Hr = IDXGISwapChain2_Present(Chain, 1, 0);
    ok(Hr == S_OK, "%s: Present: %#lx\n", Name, Hr);
    return Hr == S_OK;
}

/* The sequence of a scene graph window: a waitable RGBA chain under a non-topmost target, presented
 * before each commit and resized to the window after the first frame. */
static void
ComposeLikeSceneGraph(CREATE_COMPOSITION CreateComposition, ID3D11Device *Device, ID3D11DeviceContext *Context,
                      IDXGIFactory2 *Factory, HWND Window)
{
    static const char Name[] = "scene graph composition";
    static const FLOAT Magenta[4] = { 1.0f, 0.0f, 1.0f, 1.0f };
    static const FLOAT Cyan[4] = { 0.0f, 1.0f, 1.0f, 1.0f };
    IDCompositionDevice *Composition = NULL;
    IDCompositionTarget *Target = NULL;
    IDCompositionVisual *Visual = NULL;
    IDXGISwapChain1 *Chain1 = NULL;
    IDXGISwapChain2 *Chain = NULL;
    DXGI_SWAP_CHAIN_DESC1 Desc = { 0 };
    COLORREF Actual = CLR_INVALID;
    HANDLE Waitable = NULL;
    RECT Client;
    POINT Point;
    HDC Screen;
    HRESULT Hr;

    GetClientRect(Window, &Client);
    Hr = CreateComposition(NULL, &IID_IDCompositionDevice, (void **)&Composition);
    ok(Hr == S_OK && Composition, "%s: DCompositionCreateDevice(NULL): %#lx\n", Name, Hr);
    if (!Composition)
        return;
    Hr = IDCompositionDevice_CreateTargetForHwnd(Composition, Window, FALSE, &Target);
    ok(Hr == S_OK && Target, "%s: CreateTargetForHwnd(FALSE): %#lx\n", Name, Hr);
    Hr = IDCompositionDevice_CreateVisual(Composition, &Visual);
    ok(Hr == S_OK && Visual, "%s: CreateVisual: %#lx\n", Name, Hr);
    Desc.Width = 320;
    Desc.Height = 240;
    Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.Scaling = DXGI_SCALING_STRETCH;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    Desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    Desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    Hr = IDXGIFactory2_CreateSwapChainForComposition(Factory, (IUnknown *)Device, &Desc, NULL, &Chain1);
    ok(Hr == S_OK && Chain1, "%s: CreateSwapChainForComposition: %#lx\n", Name, Hr);
    if (Chain1)
        Hr = IDXGISwapChain1_QueryInterface(Chain1, &IID_IDXGISwapChain2, (void **)&Chain);
    ok(Hr == S_OK && Chain, "%s: IDXGISwapChain2: %#lx\n", Name, Hr);
    if (Target && Visual && Chain)
    {
        Hr = IDXGISwapChain2_SetMaximumFrameLatency(Chain, 2);
        ok(Hr == S_OK, "%s: SetMaximumFrameLatency: %#lx\n", Name, Hr);
        Waitable = IDXGISwapChain2_GetFrameLatencyWaitableObject(Chain);
        ok(Waitable != NULL, "%s: no frame latency waitable object\n", Name);
        Hr = IDCompositionVisual_SetContent(Visual, (IUnknown *)Chain);
        ok(Hr == S_OK, "%s: SetContent: %#lx\n", Name, Hr);
        Hr = IDCompositionTarget_SetRoot(Target, Visual);
        ok(Hr == S_OK, "%s: SetRoot: %#lx\n", Name, Hr);
        if (Waitable)
            ok(WaitForSingleObject(Waitable, 1000) == WAIT_OBJECT_0, "%s: the first frame is not available\n", Name);
        if (ClearAndPresent(Name, Device, Context, Chain, Magenta))
        {
            Hr = IDCompositionDevice_Commit(Composition);
            ok(Hr == S_OK, "%s: Commit: %#lx\n", Name, Hr);
        }
        Hr = IDXGISwapChain2_ResizeBuffers(Chain, 2, Client.right - Client.left, Client.bottom - Client.top,
                                           DXGI_FORMAT_R8G8B8A8_UNORM,
                                           DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT);
        ok(Hr == S_OK, "%s: ResizeBuffers: %#lx\n", Name, Hr);
        if (Waitable)
            ok(WaitForSingleObject(Waitable, 1000) == WAIT_OBJECT_0, "%s: the resized frame is not available\n", Name);
        if (Hr == S_OK && ClearAndPresent(Name, Device, Context, Chain, Cyan))
        {
            Hr = IDCompositionDevice_Commit(Composition);
            ok(Hr == S_OK, "%s: Commit after resize: %#lx\n", Name, Hr);
            Point.x = (Client.left + Client.right) / 2;
            Point.y = (Client.top + Client.bottom) / 2;
            ClientToScreen(Window, &Point);
            Screen = GetDC(NULL);
            ok(WaitForScreenColor(Screen, Point, RGB(0, 255, 255), &Actual),
               "%s: the resized frame is not on screen at (%ld,%ld): 0x%06lx\n", Name, Point.x, Point.y, Actual);
            ReleaseDC(NULL, Screen);
        }
        if (Waitable)
            CloseHandle(Waitable);
        IDCompositionVisual_SetContent(Visual, NULL);
        IDCompositionTarget_SetRoot(Target, NULL);
        IDCompositionDevice_Commit(Composition);
    }
    if (Chain)
        IDXGISwapChain2_Release(Chain);
    if (Chain1)
        IDXGISwapChain1_Release(Chain1);
    if (Visual)
        IDCompositionVisual_Release(Visual);
    if (Target)
        IDCompositionTarget_Release(Target);
    IDCompositionDevice_Release(Composition);
}

typedef struct _SCENE_WINDOW
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    IDCompositionDevice *Composition;
    IDCompositionTarget *Target;
    IDCompositionVisual *Visual;
    IDXGISwapChain2 *Chain;
} SCENE_WINDOW;

static BOOL
SceneWindowStart(const char *Name, CREATE_COMPOSITION CreateComposition, CREATE_DEVICE Create, HWND Window,
                 SCENE_WINDOW *Scene)
{
    IDXGISwapChain1 *Chain1 = NULL;
    IDXGIDevice *Dxgi = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIFactory2 *Factory = NULL;
    DXGI_SWAP_CHAIN_DESC1 Desc = { 0 };
    RECT Client;
    HRESULT Hr;

    ZeroMemory(Scene, sizeof(*Scene));
    Hr = Create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                D3D11_SDK_VERSION, &Scene->Device, NULL, &Scene->Context);
    ok(Hr == S_OK, "%s: D3D11CreateDevice: %#lx\n", Name, Hr);
    if (FAILED(Hr))
        return FALSE;
    Hr = ID3D11Device_QueryInterface(Scene->Device, &IID_IDXGIDevice, (void **)&Dxgi);
    if (Dxgi) Hr = IDXGIDevice_GetAdapter(Dxgi, &Adapter);
    if (Adapter) Hr = IDXGIAdapter_GetParent(Adapter, &IID_IDXGIFactory2, (void **)&Factory);
    ok(Hr == S_OK && Factory, "%s: IDXGIFactory2: %#lx\n", Name, Hr);
    Hr = CreateComposition(NULL, &IID_IDCompositionDevice, (void **)&Scene->Composition);
    ok(Hr == S_OK && Scene->Composition, "%s: DCompositionCreateDevice(NULL): %#lx\n", Name, Hr);
    if (Scene->Composition)
    {
        Hr = IDCompositionDevice_CreateTargetForHwnd(Scene->Composition, Window, FALSE, &Scene->Target);
        ok(Hr == S_OK && Scene->Target, "%s: CreateTargetForHwnd(FALSE): %#lx\n", Name, Hr);
        Hr = IDCompositionDevice_CreateVisual(Scene->Composition, &Scene->Visual);
        ok(Hr == S_OK && Scene->Visual, "%s: CreateVisual: %#lx\n", Name, Hr);
    }
    GetClientRect(Window, &Client);
    Desc.Width = Client.right - Client.left;
    Desc.Height = Client.bottom - Client.top;
    Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.Scaling = DXGI_SCALING_STRETCH;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    Desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    Desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    if (Factory)
    {
        Hr = IDXGIFactory2_CreateSwapChainForComposition(Factory, (IUnknown *)Scene->Device, &Desc, NULL, &Chain1);
        ok(Hr == S_OK && Chain1, "%s: CreateSwapChainForComposition: %#lx\n", Name, Hr);
    }
    if (Chain1)
    {
        Hr = IDXGISwapChain1_QueryInterface(Chain1, &IID_IDXGISwapChain2, (void **)&Scene->Chain);
        IDXGISwapChain1_Release(Chain1);
    }
    if (Factory) IDXGIFactory2_Release(Factory);
    if (Adapter) IDXGIAdapter_Release(Adapter);
    if (Dxgi) IDXGIDevice_Release(Dxgi);
    if (!Scene->Target || !Scene->Visual || !Scene->Chain)
        return FALSE;
    Hr = IDCompositionVisual_SetContent(Scene->Visual, (IUnknown *)Scene->Chain);
    ok(Hr == S_OK, "%s: SetContent: %#lx\n", Name, Hr);
    Hr = IDCompositionTarget_SetRoot(Scene->Target, Scene->Visual);
    ok(Hr == S_OK, "%s: SetRoot: %#lx\n", Name, Hr);
    return TRUE;
}

static void
SceneWindowFrame(const char *Name, SCENE_WINDOW *Scene, const FLOAT Color[4])
{
    HRESULT Hr;

    if (ClearAndPresent(Name, Scene->Device, Scene->Context, Scene->Chain, Color))
    {
        Hr = IDCompositionDevice_Commit(Scene->Composition);
        ok(Hr == S_OK, "%s: Commit: %#lx\n", Name, Hr);
    }
}

static void
SceneWindowCheck(const char *Name, HWND Window, COLORREF Expected)
{
    COLORREF Actual = CLR_INVALID;
    RECT Client;
    POINT Point;
    HDC Screen;

    GetClientRect(Window, &Client);
    Point.x = (Client.left + Client.right) / 2;
    Point.y = (Client.top + Client.bottom) / 2;
    ClientToScreen(Window, &Point);
    Screen = GetDC(NULL);
    ok(WaitForScreenColor(Screen, Point, Expected, &Actual), "%s: the frame is not on screen at (%ld,%ld): 0x%06lx\n",
       Name, Point.x, Point.y, Actual);
    ReleaseDC(NULL, Screen);
}

static void
SceneWindowStop(SCENE_WINDOW *Scene)
{
    if (Scene->Visual && Scene->Target && Scene->Composition)
    {
        IDCompositionVisual_SetContent(Scene->Visual, NULL);
        IDCompositionTarget_SetRoot(Scene->Target, NULL);
        IDCompositionDevice_Commit(Scene->Composition);
    }
    if (Scene->Chain) IDXGISwapChain2_Release(Scene->Chain);
    if (Scene->Visual) IDCompositionVisual_Release(Scene->Visual);
    if (Scene->Target) IDCompositionTarget_Release(Scene->Target);
    if (Scene->Composition) IDCompositionDevice_Release(Scene->Composition);
    if (Scene->Context) ID3D11DeviceContext_Release(Scene->Context);
    if (Scene->Device) ID3D11Device_Release(Scene->Device);
}

/* Two windows of one process composed at the same time, each with its own device. */
static void
ComposeTwoSceneWindows(CREATE_COMPOSITION CreateComposition, CREATE_DEVICE Create, HINSTANCE Instance)
{
    static const FLOAT Orange[4] = { 1.0f, 0.5f, 0.0f, 1.0f };
    static const FLOAT Purple[4] = { 0.5f, 0.0f, 1.0f, 1.0f };
    SCENE_WINDOW First, Second;
    HWND Main, Dialog;
    BOOL FirstReady, SecondReady;

    Main = CreateWindowExW(0, L"FramelessPresent", L"main", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME |
                           WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 100, 100, 400, 300,
                           NULL, NULL, Instance, NULL);
    Dialog = CreateWindowExW(WS_EX_TOPMOST | WS_EX_LAYERED, L"FramelessPresent", L"dialog",
                             WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 440, 205, 560, 442, NULL, NULL, Instance,
                             NULL);
    ok(Main != NULL && Dialog != NULL, "CreateWindow: %lu\n", GetLastError());
    if (!Main || !Dialog)
    {
        if (Main) DestroyWindow(Main);
        if (Dialog) DestroyWindow(Dialog);
        return;
    }
    SetLayeredWindowAttributes(Dialog, 0, 255, LWA_ALPHA);
    ShowWindow(Main, SW_SHOWMAXIMIZED);
    ShowWindow(Dialog, SW_SHOW);
    UpdateWindow(Main);
    UpdateWindow(Dialog);
    FirstReady = SceneWindowStart("main window", CreateComposition, Create, Main, &First);
    SecondReady = SceneWindowStart("dialog", CreateComposition, Create, Dialog, &Second);
    if (FirstReady && SecondReady)
    {
        SceneWindowFrame("main window", &First, Orange);
        SceneWindowFrame("dialog", &Second, Purple);
        SceneWindowCheck("dialog", Dialog, RGB(128, 0, 255));
        {
            POINT Outside = { 100, 100 };
            COLORREF Actual = CLR_INVALID;
            HDC Screen = GetDC(NULL);

            ok(WaitForScreenColor(Screen, Outside, RGB(255, 128, 0), &Actual),
               "main window: the frame is not on screen beside the dialog: 0x%06lx\n", Actual);
            ReleaseDC(NULL, Screen);
        }
    }
    SceneWindowStop(&Second);
    SceneWindowStop(&First);
    DestroyWindow(Dialog);
    DestroyWindow(Main);
}

typedef struct _COMPOSE_JOB
{
    CREATE_COMPOSITION CreateComposition;
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    IDXGIFactory2 *Factory;
    HWND Window;
} COMPOSE_JOB;

static DWORD WINAPI
ComposeThread(LPVOID Param)
{
    static const FLOAT Yellow[4] = { 1.0f, 1.0f, 0.0f, 1.0f };
    COMPOSE_JOB *Job = Param;

    ComposeAndCheck("frameless maximized dcomp from another thread", Job->CreateComposition, Job->Device, Job->Context,
                    Job->Factory, Job->Window, Yellow, RGB(255, 255, 0));
    return 0;
}

static void
ComposeFromThread(COMPOSE_JOB *Job)
{
    HANDLE Thread = CreateThread(NULL, 0, ComposeThread, Job, 0, NULL);
    DWORD Start = GetTickCount();
    DWORD Wait;
    MSG Msg;

    ok(Thread != NULL, "CreateThread: %lu\n", GetLastError());
    if (!Thread)
        return;
    do
    {
        Wait = MsgWaitForMultipleObjects(1, &Thread, FALSE, 100, QS_ALLINPUT);
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    } while (Wait != WAIT_OBJECT_0 && GetTickCount() - Start < 10000);
    ok(Wait == WAIT_OBJECT_0, "the composing thread did not finish\n");
    CloseHandle(Thread);
}

START_TEST(frameless_present)
{
    static const FLOAT Red[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    static const FLOAT Green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    static const FLOAT Blue[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
    WNDCLASSW Class = { 0 };
    HMODULE Dcomp = LoadLibraryW(L"dcomp.dll");
    CREATE_COMPOSITION CreateComposition = Dcomp ? (CREATE_COMPOSITION)GetProcAddress(Dcomp, "DCompositionCreateDevice") : NULL;
    HMODULE Runtime = LoadLibraryW(L"d3d11.dll");
    if (!Runtime) { skip("D3D11 unavailable\n"); return; }
    CREATE_DEVICE Create = (CREATE_DEVICE)GetProcAddress(Runtime, "D3D11CreateDevice");
    if (!Create) { skip("D3D11CreateDevice unavailable\n"); return; }

    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    HRESULT Hr = Create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                        NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(Hr)) { skip("Hardware D3D11 unavailable: %#lx\n", Hr); return; }

    IDXGIDevice *Dxgi = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIFactory2 *Factory = NULL;
    Hr = ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&Dxgi);
    if (Dxgi) Hr = IDXGIDevice_GetAdapter(Dxgi, &Adapter);
    if (Adapter) Hr = IDXGIAdapter_GetParent(Adapter, &IID_IDXGIFactory2, (void **)&Factory);
    ok(Hr == S_OK && Factory, "IDXGIFactory2: %#lx\n", Hr);

    Class.lpfnWndProc = FramelessProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = L"FramelessPresent";
    ok(RegisterClassW(&Class) != 0, "RegisterClass: %lu\n", GetLastError());

    if (Factory)
    {
        HWND Plain = CreateWindowExW(WS_EX_TOPMOST, L"FramelessPresent", L"plain",
                                     WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 500, 300, 320, 240,
                                     NULL, NULL, Class.hInstance, NULL);
        ok(Plain != NULL, "CreateWindow(plain): %lu\n", GetLastError());
        if (Plain)
        {
            ShowAndCheckPaint("plain popup", Plain, SW_SHOW);
            PresentAndCheck("plain popup", Device, Context, Factory, Plain, Blue, RGB(0, 0, 255));
            if (CreateComposition)
                ComposeAndCheck("plain popup dcomp", CreateComposition, Device, Context, Factory, Plain, Green,
                                RGB(0, 255, 0));
            DestroyWindow(Plain);
        }

        HWND Frameless = CreateWindowExW(WS_EX_TOPMOST, L"FramelessPresent", L"frameless",
                                         WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX |
                                         WS_MAXIMIZEBOX | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                                         100, 100, 400, 300, NULL, NULL, Class.hInstance, NULL);
        ok(Frameless != NULL, "CreateWindow(frameless): %lu\n", GetLastError());
        if (Frameless)
        {
            RECT WindowRect, ClientRect;
            POINT ClientOrigin = { 0, 0 };

            ShowAndCheckPaint("frameless maximized", Frameless, SW_SHOWMAXIMIZED);
            GetWindowRect(Frameless, &WindowRect);
            GetClientRect(Frameless, &ClientRect);
            ClientToScreen(Frameless, &ClientOrigin);
            ok(ClientOrigin.x == WindowRect.left && ClientOrigin.y == WindowRect.top &&
               ClientRect.right == WindowRect.right - WindowRect.left &&
               ClientRect.bottom == WindowRect.bottom - WindowRect.top,
               "frameless client (%ld,%ld %ldx%ld) is not the window (%ld,%ld,%ld,%ld)\n", ClientOrigin.x,
               ClientOrigin.y, ClientRect.right, ClientRect.bottom, WindowRect.left, WindowRect.top,
               WindowRect.right, WindowRect.bottom);
            PresentAndCheck("frameless maximized", Device, Context, Factory, Frameless, Red, RGB(255, 0, 0));
            if (CreateComposition)
                ComposeAndCheck("frameless maximized dcomp", CreateComposition, Device, Context, Factory, Frameless,
                                Blue, RGB(0, 0, 255));
            if (CreateComposition)
            {
                COMPOSE_JOB Job = { CreateComposition, Device, Context, Factory, Frameless };

                ComposeFromThread(&Job);
            }
            if (CreateComposition)
                ComposeLikeSceneGraph(CreateComposition, Device, Context, Factory, Frameless);
            DestroyWindow(Frameless);
        }

        HWND Layered = CreateWindowExW(WS_EX_TOPMOST | WS_EX_LAYERED, L"FramelessPresent", L"layered",
                                       WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 300, 200, 320, 240,
                                       NULL, NULL, Class.hInstance, NULL);
        ok(Layered != NULL, "CreateWindow(layered): %lu\n", GetLastError());
        if (Layered)
        {
            ok(SetLayeredWindowAttributes(Layered, 0, 255, LWA_ALPHA), "SetLayeredWindowAttributes: %lu\n",
               GetLastError());
            ShowAndCheckPaint("layered", Layered, SW_SHOW);
            PresentAndCheck("layered", Device, Context, Factory, Layered, Green, RGB(0, 255, 0));
            if (CreateComposition)
                ComposeAndCheck("layered dcomp", CreateComposition, Device, Context, Factory, Layered, Red,
                                RGB(255, 0, 0));
            DestroyWindow(Layered);
        }
    }

    if (Factory && CreateComposition)
        ComposeTwoSceneWindows(CreateComposition, Create, Class.hInstance);
    ok(CreateComposition != NULL, "DCompositionCreateDevice is unavailable\n");
    UnregisterClassW(L"FramelessPresent", Class.hInstance);
    if (Factory) IDXGIFactory2_Release(Factory);
    if (Adapter) IDXGIAdapter_Release(Adapter);
    if (Dxgi) IDXGIDevice_Release(Dxgi);
    ID3D11DeviceContext_Release(Context);
    ID3D11Device_Release(Device);
}
