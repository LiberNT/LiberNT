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

static CALL_ONE_PARAM CallCompositor;
static LONG Refused;
static BOOL Hooked, Gone;

/* The compositor takes one frame, then goes away: it hands the frame back and refuses every call after that */
static DWORD_PTR NTAPI
AskCompositor(DWORD_PTR Param, DWORD Routine)
{
    DWM_DX_SURFACE_EXCHANGE Frame;
    DWORD_PTR Result;

    if (Routine != DWM_ROUTINE_DXSURFACE)
        return CallCompositor(Param, Routine);
    if (Gone)
    {
        InterlockedIncrement(&Refused);
        return (DWORD_PTR)(LONG_PTR)STATUS_DEVICE_NOT_READY;
    }
    Result = CallCompositor(Param, Routine);
    Frame = *(const DWM_DX_SURFACE_EXCHANGE *)Param;
    if ((NTSTATUS)Result >= 0 && (Frame.Action == DWM_DX_SURFACE_PUBLISH || Frame.Action == DWM_DX_SURFACE_UPDATE))
    {
        if (Frame.Action == DWM_DX_SURFACE_PUBLISH)
        {
            Frame.Action = DWM_DX_SURFACE_UNREGISTER;
            ok((NTSTATUS)CallCompositor((DWORD_PTR)&Frame, Routine) >= 0, "The frame could not be handed back\n");
        }
        Gone = TRUE;
    }
    return Result;
}

static void
TestChain(IDXGIFactory2 *Factory, IUnknown *Device, PCWSTR Runtime, HWND Window, DXGI_SWAP_EFFECT Effect)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = { 64, 64, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, { 1, 0 }, DXGI_USAGE_RENDER_TARGET_OUTPUT };
    IDXGISwapChain1 *Chain;
    BOOL Direct, Shared;
    HRESULT Hr;
    UINT Frame;

    Desc.BufferCount = 2;
    Desc.SwapEffect = Effect;
    Hr = IDXGIFactory2_CreateSwapChainForHwnd(Factory, Device, Window, &Desc, NULL, NULL, &Chain);
    ok(Hr == S_OK, "Effect %u: CreateSwapChainForHwnd returned %#lx\n", Effect, Hr);
    if (Hr != S_OK)
        return;

    Gone = FALSE;
    Direct = RedirectIat(GetModuleHandleW(Runtime), "win32u.dll", "NtUserCallOneParam", (ULONG_PTR)AskCompositor,
                         (ULONG_PTR *)&CallCompositor);
    Shared = RedirectIat(LoadLibraryW(L"dwmapi.dll"), "win32u.dll", "NtUserCallOneParam", (ULONG_PTR)AskCompositor,
                         (ULONG_PTR *)&CallCompositor);
    Hr = IDXGISwapChain1_Present(Chain, 0, 0);
    ok(Hr == S_OK, "Effect %u: the first Present returned %#lx\n", Effect, Hr);
    for (Frame = 0; Frame < 4; Frame++)
    {
        Hr = IDXGISwapChain1_Present(Chain, 0, 0);
        ok(Hr == S_OK, "Effect %u: Present %u without the compositor returned %#lx\n", Effect, Frame, Hr);
    }
    Hr = IDXGISwapChain1_ResizeBuffers(Chain, 2, 32, 48, DXGI_FORMAT_UNKNOWN, 0);
    ok(Hr == S_OK, "Effect %u: ResizeBuffers without the compositor returned %#lx\n", Effect, Hr);
    Hr = IDXGISwapChain1_Present(Chain, 0, 0);
    ok(Hr == S_OK, "Effect %u: Present after the resize returned %#lx\n", Effect, Hr);
    Hooked = Hooked || (Direct && Shared);
    if (Direct)
        RestoreIat(GetModuleHandleW(Runtime), "win32u.dll", "NtUserCallOneParam", (ULONG_PTR)CallCompositor);
    if (Shared)
        RestoreIat(GetModuleHandleW(L"dwmapi.dll"), "win32u.dll", "NtUserCallOneParam", (ULONG_PTR)CallCompositor);

    Hr = IDXGISwapChain1_Present(Chain, 0, 0);
    ok(Hr == S_OK, "Effect %u: Present with the compositor back returned %#lx\n", Effect, Hr);
    Hr = IDXGISwapChain1_GetDesc1(Chain, &Desc);
    ok(Hr == S_OK && Desc.Width == 32 && Desc.Height == 48, "Effect %u: the chain is %ux%u, %#lx\n", Effect, Desc.Width,
       Desc.Height, Hr);
    IDXGISwapChain1_Release(Chain);
}

static void
TestEffects(IDXGIFactory2 *Factory, IUnknown *Device, PCWSTR Runtime, BOOL FlipOnly)
{
    static const DXGI_SWAP_EFFECT Effects[] =
    {
        DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, DXGI_SWAP_EFFECT_FLIP_DISCARD, DXGI_SWAP_EFFECT_SEQUENTIAL, DXGI_SWAP_EFFECT_DISCARD
    };
    HWND Window;
    UINT i;

    for (i = 0; i < (FlipOnly ? 2 : _countof(Effects)); i++)
    {
        Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"STATIC", L"no compositor", WS_POPUP | WS_VISIBLE, 40, 40,
                                 64, 64, NULL, NULL, NULL, NULL);
        ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
        TestChain(Factory, Device, Runtime, Window, Effects[i]);
        DestroyWindow(Window);
    }
}

static void
TestDirect3D11(IDXGIFactory2 *Factory, D3D_DRIVER_TYPE Type)
{
    PFN_D3D11_CREATE_DEVICE CreateDevice = (PFN_D3D11_CREATE_DEVICE)GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice");
    ID3D11Device *Device;
    HRESULT Hr;

    trace("Direct3D 11, driver type %u\n", Type);
    Hr = CreateDevice(NULL, Type, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, NULL);
    ok(Hr == S_OK, "Driver type %u: D3D11CreateDevice returned %#lx\n", Type, Hr);
    if (Hr != S_OK)
        return;
    TestEffects(Factory, (IUnknown *)Device, L"d3d11.dll", FALSE);
    Hr = ID3D11Device_GetDeviceRemovedReason(Device);
    ok(Hr == S_OK, "Driver type %u: the device was removed: %#lx\n", Type, Hr);
    ID3D11Device_Release(Device);
}

static void
TestDirect3D12(IDXGIFactory2 *Factory)
{
    PFN_D3D12_CREATE_DEVICE CreateDevice = (PFN_D3D12_CREATE_DEVICE)GetProcAddress(LoadLibraryW(L"d3d12.dll"), "D3D12CreateDevice");
    D3D12_COMMAND_QUEUE_DESC Desc = { D3D12_COMMAND_LIST_TYPE_DIRECT };
    ID3D12CommandQueue *Queue;
    ID3D12Device *Device;
    HRESULT Hr;

    trace("Direct3D 12\n");
    Hr = CreateDevice ? CreateDevice(NULL, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&Device) : E_NOTIMPL;
    ok(Hr == S_OK, "D3D12CreateDevice returned %#lx\n", Hr);
    if (Hr != S_OK)
        return;
    Hr = ID3D12Device_CreateCommandQueue(Device, &Desc, &IID_ID3D12CommandQueue, (void **)&Queue);
    ok(Hr == S_OK, "CreateCommandQueue returned %#lx\n", Hr);
    if (Hr == S_OK)
    {
        TestEffects(Factory, (IUnknown *)Queue, L"d3d12.dll", TRUE);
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
    Hr = CreateFactory(&IID_IDXGIFactory2, (void **)&Factory);
    ok(Hr == S_OK, "CreateDXGIFactory1 returned %#lx\n", Hr);
    if (Hr != S_OK)
        return;
    TestDirect3D11(Factory, D3D_DRIVER_TYPE_HARDWARE);
    TestDirect3D11(Factory, D3D_DRIVER_TYPE_WARP);
    TestDirect3D12(Factory);
    if (Hooked)
        ok(Refused != 0, "The compositor was never asked\n");
    IDXGIFactory2_Release(Factory);
}
