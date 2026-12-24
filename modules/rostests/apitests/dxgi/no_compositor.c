/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Presenting and resizing while the desktop compositor is not running
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define WIN32_NO_STATUS
#include <apitest.h>
#include <windows.h>
#include <ndk/rtlfuncs.h>
#include <initguid.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <delayimp.h>
#include <apitest_iathook.h>
#include <libernt/dwmframe.h>

typedef DWORD_PTR (NTAPI *CALL_ONE_PARAM)(DWORD_PTR Param, DWORD Routine);

enum { FROM_RUNTIME, FROM_DWMAPI, CALLERS };

static CALL_ONE_PARAM CallCompositor;
static enum { TAKES_ONE, GONE, BACK } Compositor;
static struct { LONG Requests, Taken, RefusedRequests, RefusedFrames, RefusedReturns, Accepted; } Calls[CALLERS];

/* The compositor takes one frame, then goes away: it hands the frame back and refuses every call until it is back */
static DWORD_PTR
AskCompositor(UINT Caller, DWORD_PTR Param, DWORD Routine)
{
    PDWM_DX_SURFACE_EXCHANGE Request = (PDWM_DX_SURFACE_EXCHANGE)Param;
    DWM_DX_SURFACE_EXCHANGE Return;
    DWORD_PTR Result;
    BOOL IsFrame;

    if (Routine != DWM_ROUTINE_DXSURFACE)
        return CallCompositor(Param, Routine);
    IsFrame = Request->Action == DWM_DX_SURFACE_PUBLISH || Request->Action == DWM_DX_SURFACE_UPDATE;
    if (Compositor == GONE)
    {
        if (IsFrame)
            InterlockedIncrement(&Calls[Caller].RefusedFrames);
        else if (Request->Action == DWM_DX_SURFACE_UNREGISTER)
            InterlockedIncrement(&Calls[Caller].RefusedReturns);
        else
            InterlockedIncrement(&Calls[Caller].RefusedRequests);
        return (DWORD_PTR)(LONG_PTR)STATUS_DEVICE_NOT_READY;
    }
    if (!IsFrame)
        InterlockedIncrement(&Calls[Caller].Requests);
    Result = CallCompositor(Param, Routine);
    if (!IsFrame || (NTSTATUS)Result < 0)
        return Result;
    if (Compositor == BACK)
    {
        InterlockedIncrement(&Calls[Caller].Accepted);
        return Result;
    }
    InterlockedIncrement(&Calls[Caller].Taken);
    if (Request->Action == DWM_DX_SURFACE_PUBLISH)
    {
        Return = *Request;
        Return.Action = DWM_DX_SURFACE_UNREGISTER;
        ok((NTSTATUS)CallCompositor((DWORD_PTR)&Return, Routine) >= 0, "The frame could not be handed back\n");
    }
    Compositor = GONE;
    return Result;
}

static DWORD_PTR NTAPI
AskFromRuntime(DWORD_PTR Param, DWORD Routine)
{
    return AskCompositor(FROM_RUNTIME, Param, Routine);
}

static DWORD_PTR NTAPI
AskFromDwmapi(DWORD_PTR Param, DWORD Routine)
{
    return AskCompositor(FROM_DWMAPI, Param, Routine);
}

static void
Paint(IUnknown *Device, IDXGISwapChain1 *Chain)
{
    static const FLOAT Red[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    ID3D11RenderTargetView *View = NULL;
    ID3D11DeviceContext *Context;
    ID3D11Texture2D *Buffer = NULL;
    ID3D11Device *Device11;
    HRESULT Hr;

    if (IUnknown_QueryInterface(Device, &IID_ID3D11Device, (void **)&Device11) != S_OK)
        return;
    ID3D11Device_GetImmediateContext(Device11, &Context);
    Hr = IDXGISwapChain1_GetBuffer(Chain, 0, &IID_ID3D11Texture2D, (void **)&Buffer);
    if (Hr == S_OK)
        Hr = ID3D11Device_CreateRenderTargetView(Device11, (ID3D11Resource *)Buffer, NULL, &View);
    ok(Hr == S_OK, "The back buffer cannot be drawn to: %#lx\n", Hr);
    if (View)
    {
        ID3D11DeviceContext_ClearRenderTargetView(Context, View, Red);
        ID3D11RenderTargetView_Release(View);
    }
    if (Buffer)
        ID3D11Texture2D_Release(Buffer);
    ID3D11DeviceContext_Release(Context);
    ID3D11Device_Release(Device11);
}

/* ResizeBuffers returns after every frame presented before it went to the compositor, so the counts read after it are final */
static void
TestChain(IDXGIFactory2 *Factory, IUnknown *Device, HMODULE Runtime, HMODULE Dwmapi, HWND Window, DXGI_SWAP_EFFECT Effect,
          BOOL FromRuntime)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = { 64, 64, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, { 1, 0 }, DXGI_USAGE_RENDER_TARGET_OUTPUT };
    IDXGISwapChain1 *Chain;
    BOOL Direct, Shared, Asked;
    COLORREF Shown;
    UINT Frame;
    HRESULT Hr;
    HDC Dc;

    Desc.BufferCount = 2;
    Desc.SwapEffect = Effect;
    Hr = IDXGIFactory2_CreateSwapChainForHwnd(Factory, Device, Window, &Desc, NULL, NULL, &Chain);
    ok(Hr == S_OK, "Effect %u: CreateSwapChainForHwnd returned %#lx\n", Effect, Hr);
    if (Hr != S_OK)
        return;

    ZeroMemory(Calls, sizeof(Calls));
    Compositor = TAKES_ONE;
    Direct = RedirectIat(Runtime, "win32u.dll", "NtUserCallOneParam", (ULONG_PTR)AskFromRuntime, (ULONG_PTR *)&CallCompositor);
    Shared = RedirectIat(Dwmapi, "win32u.dll", "NtUserCallOneParam", (ULONG_PTR)AskFromDwmapi, (ULONG_PTR *)&CallCompositor);
    ok(Direct && Shared, "Effect %u: the calls to the compositor are not seen: %d, %d\n", Effect, Direct, Shared);

    Hr = IDXGISwapChain1_Present(Chain, 0, 0);
    ok(Hr == S_OK, "Effect %u: the first Present returned %#lx\n", Effect, Hr);
    /* A chain that shares no buffer with the compositor asks it for a surface during Present */
    if (Calls[FROM_DWMAPI].Requests != 0)
        Compositor = GONE;
    for (Frame = 0; Frame < 4; Frame++)
    {
        Hr = IDXGISwapChain1_Present(Chain, 0, 0);
        ok(Hr == S_OK, "Effect %u: Present %u without the compositor returned %#lx\n", Effect, Frame, Hr);
    }
    Hr = IDXGISwapChain1_ResizeBuffers(Chain, 2, 32, 48, DXGI_FORMAT_UNKNOWN, 0);
    ok(Hr == S_OK, "Effect %u: ResizeBuffers without the compositor returned %#lx\n", Effect, Hr);
    Hr = IDXGISwapChain1_GetDesc1(Chain, &Desc);
    ok(Hr == S_OK && Desc.Width == 32 && Desc.Height == 48, "Effect %u: the chain is %ux%u, %#lx\n", Effect, Desc.Width,
       Desc.Height, Hr);

    Asked = Calls[FROM_DWMAPI].Requests != 0 || Calls[FROM_DWMAPI].Taken != 0;
    trace("Effect %u: %s: %ld frames, %ld returns and %ld requests refused\n", Effect,
          Calls[FROM_RUNTIME].Taken ? "published by the runtime" : Asked ? "published by dwmapi" : "drawn into the window",
          Calls[FROM_RUNTIME].RefusedFrames + Calls[FROM_DWMAPI].RefusedFrames, Calls[FROM_RUNTIME].RefusedReturns,
          Calls[FROM_DWMAPI].RefusedRequests);
    ok(Calls[FROM_RUNTIME].Taken == 1 || !FromRuntime, "Effect %u: the runtime published no frame\n", Effect);
    if (Calls[FROM_RUNTIME].Taken)
    {
        ok(Calls[FROM_RUNTIME].RefusedFrames != 0, "Effect %u: no frame was refused\n", Effect);
        ok(Calls[FROM_RUNTIME].RefusedReturns != 0, "Effect %u: the return of the first frame was not refused\n", Effect);
    }
    else if (Asked)
    {
        ok(Calls[FROM_DWMAPI].RefusedRequests + Calls[FROM_DWMAPI].RefusedFrames != 0, "Effect %u: nothing was refused\n", Effect);
    }

    Hr = IDXGISwapChain1_Present(Chain, 0, 0);
    ok(Hr == S_OK, "Effect %u: Present after the resize returned %#lx\n", Effect, Hr);
    Hr = IDXGISwapChain1_ResizeBuffers(Chain, 2, 48, 32, DXGI_FORMAT_UNKNOWN, 0);
    ok(Hr == S_OK, "Effect %u: the second ResizeBuffers returned %#lx\n", Effect, Hr);

    Compositor = BACK;
    Paint(Device, Chain);
    Hr = IDXGISwapChain1_Present(Chain, 0, 0);
    ok(Hr == S_OK, "Effect %u: Present with the compositor back returned %#lx\n", Effect, Hr);
    Hr = IDXGISwapChain1_ResizeBuffers(Chain, 2, 64, 64, DXGI_FORMAT_UNKNOWN, 0);
    ok(Hr == S_OK, "Effect %u: ResizeBuffers with the compositor back returned %#lx\n", Effect, Hr);
    if (Calls[FROM_RUNTIME].Taken || Asked)
    {
        ok(Calls[FROM_RUNTIME].Accepted + Calls[FROM_DWMAPI].Accepted == 1, "Effect %u: the compositor accepted %ld and %ld frames\n",
           Effect, Calls[FROM_RUNTIME].Accepted, Calls[FROM_DWMAPI].Accepted);
    }
    else
    {
        Dc = GetDC(Window);
        Shown = Dc ? GetPixel(Dc, 10, 10) : CLR_INVALID;
        ok(Shown == RGB(255, 0, 0), "Effect %u: the window shows %#lx\n", Effect, Shown);
        if (Dc)
            ReleaseDC(Window, Dc);
    }
    IDXGISwapChain1_Release(Chain);
    if (Direct)
        RestoreIat(Runtime, "win32u.dll", "NtUserCallOneParam", (ULONG_PTR)CallCompositor);
    if (Shared)
        RestoreIat(Dwmapi, "win32u.dll", "NtUserCallOneParam", (ULONG_PTR)CallCompositor);
}

static void
TestEffects(IDXGIFactory2 *Factory, IUnknown *Device, HMODULE Runtime, BOOL FlipOnly, BOOL FromRuntime)
{
    static const DXGI_SWAP_EFFECT Effects[] =
    {
        DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, DXGI_SWAP_EFFECT_FLIP_DISCARD, DXGI_SWAP_EFFECT_SEQUENTIAL, DXGI_SWAP_EFFECT_DISCARD
    };
    HMODULE Dwmapi = LoadLibraryW(L"dwmapi.dll");
    HWND Window;
    UINT i;

    ok(Dwmapi != NULL, "dwmapi.dll was not loaded: %lu\n", GetLastError());
    if (Dwmapi == NULL)
        return;
    for (i = 0; i < (FlipOnly ? 2 : _countof(Effects)); i++)
    {
        Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"STATIC", L"no compositor", WS_POPUP | WS_VISIBLE, 40, 40,
                                 64, 64, NULL, NULL, NULL, NULL);
        ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
        if (Window == NULL)
            continue;
        TestChain(Factory, Device, Runtime, Dwmapi, Window, Effects[i], FromRuntime);
        DestroyWindow(Window);
    }
}

static void
TestDirect3D11(IDXGIFactory2 *Factory, D3D_DRIVER_TYPE Type)
{
    HMODULE Runtime = LoadLibraryW(L"d3d11.dll");
    PFN_D3D11_CREATE_DEVICE CreateDevice = (PFN_D3D11_CREATE_DEVICE)GetProcAddress(Runtime, "D3D11CreateDevice");
    ID3D11Device *Device;
    HRESULT Hr;

    trace("Direct3D 11, driver type %u\n", Type);
    ok(CreateDevice != NULL, "D3D11CreateDevice was not found: %lu\n", GetLastError());
    if (CreateDevice == NULL)
        return;
    Hr = CreateDevice(NULL, Type, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, NULL);
    ok(Hr == S_OK, "Driver type %u: D3D11CreateDevice returned %#lx\n", Type, Hr);
    if (Hr != S_OK)
        return;
    TestEffects(Factory, (IUnknown *)Device, Runtime, FALSE, Type == D3D_DRIVER_TYPE_HARDWARE);
    Hr = ID3D11Device_GetDeviceRemovedReason(Device);
    ok(Hr == S_OK, "Driver type %u: the device was removed: %#lx\n", Type, Hr);
    ID3D11Device_Release(Device);
}

static void
TestDirect3D12(IDXGIFactory2 *Factory)
{
    HMODULE Runtime = LoadLibraryW(L"d3d12.dll");
    PFN_D3D12_CREATE_DEVICE CreateDevice = (PFN_D3D12_CREATE_DEVICE)GetProcAddress(Runtime, "D3D12CreateDevice");
    D3D12_COMMAND_QUEUE_DESC Desc = { D3D12_COMMAND_LIST_TYPE_DIRECT };
    ID3D12CommandQueue *Queue;
    ID3D12Device *Device;
    HRESULT Hr;

    trace("Direct3D 12\n");
    ok(CreateDevice != NULL, "D3D12CreateDevice was not found: %lu\n", GetLastError());
    if (CreateDevice == NULL)
        return;
    Hr = CreateDevice(NULL, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&Device);
    ok(Hr == S_OK, "D3D12CreateDevice returned %#lx\n", Hr);
    if (Hr != S_OK)
        return;
    Hr = ID3D12Device_CreateCommandQueue(Device, &Desc, &IID_ID3D12CommandQueue, (void **)&Queue);
    ok(Hr == S_OK, "CreateCommandQueue returned %#lx\n", Hr);
    if (Hr == S_OK)
    {
        TestEffects(Factory, (IUnknown *)Queue, Runtime, TRUE, FALSE);
        ID3D12CommandQueue_Release(Queue);
    }
    Hr = ID3D12Device_GetDeviceRemovedReason(Device);
    ok(Hr == S_OK, "Direct3D 12: the device was removed: %#lx\n", Hr);
    ID3D12Device_Release(Device);
}

START_TEST(no_compositor)
{
    HRESULT (WINAPI *CreateFactory)(REFIID, void **);
    IDXGIFactory2 *Factory;
    HRESULT Hr;

    CreateFactory = (void *)GetProcAddress(LoadLibraryW(L"dxgi.dll"), "CreateDXGIFactory1");
    ok(CreateFactory != NULL, "CreateDXGIFactory1 was not found: %lu\n", GetLastError());
    if (CreateFactory == NULL)
        return;
    Hr = CreateFactory(&IID_IDXGIFactory2, (void **)&Factory);
    ok(Hr == S_OK, "CreateDXGIFactory1 returned %#lx\n", Hr);
    if (Hr != S_OK)
        return;
    TestDirect3D11(Factory, D3D_DRIVER_TYPE_HARDWARE);
    TestDirect3D11(Factory, D3D_DRIVER_TYPE_WARP);
    TestDirect3D12(Factory);
    IDXGIFactory2_Release(Factory);
}
