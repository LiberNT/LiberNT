/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Resizing a swap chain while the desktop compositor still holds one of its frames
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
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
static HANDLE NeverSeen;
static BOOL Holding;
static LONG Held, Accepted;

/* The compositor signals another event, so the runtime never hears that the frame was let go */
static DWORD_PTR NTAPI
HoldFrame(DWORD_PTR Param, DWORD Routine)
{
    PDWM_DX_SURFACE_EXCHANGE Request = (PDWM_DX_SURFACE_EXCHANGE)Param;
    DWORD_PTR Result;
    ULONGLONG Event;

    if (Routine != DWM_ROUTINE_DXSURFACE || Request->Action != DWM_DX_SURFACE_PUBLISH)
        return CallCompositor(Param, Routine);
    if (!Holding)
    {
        Result = CallCompositor(Param, Routine);
        if ((NTSTATUS)Result >= 0)
            InterlockedIncrement(&Accepted);
        return Result;
    }
    Event = Request->ReadyEvent;
    Request->ReadyEvent = (ULONG_PTR)NeverSeen;
    Result = CallCompositor(Param, Routine);
    Request->ReadyEvent = Event;
    if ((NTSTATUS)Result >= 0)
        InterlockedIncrement(&Held);
    return Result;
}

static void
TestChain(IDXGIFactory2 *Factory, IUnknown *Device, HMODULE Runtime, PCSTR Name, DXGI_SWAP_EFFECT Effect)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = { 64, 64, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, { 1, 0 }, DXGI_USAGE_RENDER_TARGET_OUTPUT };
    IDXGISwapChain1 *Chain = NULL;
    HWND Window;
    HRESULT Hr;

    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"STATIC", L"held frame", WS_POPUP | WS_VISIBLE, 40, 40,
                             64, 64, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "%s: CreateWindowExW failed: %lu\n", Name, GetLastError());
    if (Window == NULL)
        return;
    Desc.BufferCount = 2;
    Desc.SwapEffect = Effect;
    Hr = IDXGIFactory2_CreateSwapChainForHwnd(Factory, Device, Window, &Desc, NULL, NULL, &Chain);
    ok(Hr == S_OK, "%s, effect %u: CreateSwapChainForHwnd returned %#lx\n", Name, Effect, Hr);
    if (Hr != S_OK)
    {
        DestroyWindow(Window);
        return;
    }
    Held = Accepted = 0;
    Holding = TRUE;
    if (!RedirectIat(Runtime, "win32u.dll", "NtUserCallOneParam", (ULONG_PTR)HoldFrame, (ULONG_PTR *)&CallCompositor))
    {
        skip("%s: the calls to the compositor are not seen\n", Name);
        IDXGISwapChain1_Release(Chain);
        DestroyWindow(Window);
        return;
    }

    Hr = IDXGISwapChain1_Present(Chain, 0, 0);
    ok(Hr == S_OK, "%s, effect %u: Present returned %#lx\n", Name, Effect, Hr);
    Hr = IDXGISwapChain1_ResizeBuffers(Chain, 2, 32, 48, DXGI_FORMAT_UNKNOWN, 0);
    ok(Held == 1, "%s, effect %u: the compositor holds %ld frames\n", Name, Effect, Held);
    ok(Hr == S_OK, "%s, effect %u: ResizeBuffers with a held frame returned %#lx\n", Name, Effect, Hr);
    Hr = IDXGISwapChain1_GetDesc1(Chain, &Desc);
    ok(Hr == S_OK && Desc.Width == 32 && Desc.Height == 48, "%s, effect %u: the chain is %ux%u, %#lx\n", Name, Effect,
       Desc.Width, Desc.Height, Hr);

    Holding = FALSE;
    Hr = IDXGISwapChain1_Present(Chain, 0, 0);
    ok(Hr == S_OK, "%s, effect %u: Present after the resize returned %#lx\n", Name, Effect, Hr);
    Hr = IDXGISwapChain1_ResizeBuffers(Chain, 2, 64, 64, DXGI_FORMAT_UNKNOWN, 0);
    ok(Hr == S_OK, "%s, effect %u: the second ResizeBuffers returned %#lx\n", Name, Effect, Hr);
    ok(Accepted == 1, "%s, effect %u: the compositor accepted %ld frames after the resize\n", Name, Effect, Accepted);

    IDXGISwapChain1_Release(Chain);
    RestoreIat(Runtime, "win32u.dll", "NtUserCallOneParam", (ULONG_PTR)CallCompositor);
    DestroyWindow(Window);
}

START_TEST(held_frame)
{
    HMODULE Runtime11 = LoadLibraryW(L"d3d11.dll"), Runtime12 = LoadLibraryW(L"d3d12.dll");
    PFN_D3D11_CREATE_DEVICE Create11 = (PFN_D3D11_CREATE_DEVICE)GetProcAddress(Runtime11, "D3D11CreateDevice");
    PFN_D3D12_CREATE_DEVICE Create12 = (PFN_D3D12_CREATE_DEVICE)GetProcAddress(Runtime12, "D3D12CreateDevice");
    HRESULT (WINAPI *CreateFactory)(REFIID, void **) =
        (void *)GetProcAddress(LoadLibraryW(L"dxgi.dll"), "CreateDXGIFactory1");
    D3D12_COMMAND_QUEUE_DESC QueueDesc = { D3D12_COMMAND_LIST_TYPE_DIRECT };
    ID3D12CommandQueue *Queue;
    ID3D11Device *Device11;
    ID3D12Device *Device12;
    IDXGIFactory2 *Factory;
    HRESULT Hr;

    ok(Create11 && Create12 && CreateFactory, "The runtimes were not found: %p, %p, %p\n", Create11, Create12, CreateFactory);
    if (!Create11 || !Create12 || !CreateFactory)
        return;
    NeverSeen = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(NeverSeen != NULL, "CreateEventW failed: %lu\n", GetLastError());
    Hr = CreateFactory(&IID_IDXGIFactory2, (void **)&Factory);
    ok(Hr == S_OK, "CreateDXGIFactory1 returned %#lx\n", Hr);
    if (Hr != S_OK)
        return;

    Hr = Create11(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &Device11,
                  NULL, NULL);
    ok(Hr == S_OK, "D3D11CreateDevice returned %#lx\n", Hr);
    if (Hr == S_OK)
    {
        TestChain(Factory, (IUnknown *)Device11, Runtime11, "Direct3D 11", DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL);
        TestChain(Factory, (IUnknown *)Device11, Runtime11, "Direct3D 11", DXGI_SWAP_EFFECT_DISCARD);
        ID3D11Device_Release(Device11);
    }

    Hr = Create12(NULL, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&Device12);
    ok(Hr == S_OK, "D3D12CreateDevice returned %#lx\n", Hr);
    if (Hr == S_OK)
    {
        Hr = ID3D12Device_CreateCommandQueue(Device12, &QueueDesc, &IID_ID3D12CommandQueue, (void **)&Queue);
        ok(Hr == S_OK, "CreateCommandQueue returned %#lx\n", Hr);
        if (Hr == S_OK)
        {
            TestChain(Factory, (IUnknown *)Queue, Runtime12, "Direct3D 12", DXGI_SWAP_EFFECT_FLIP_DISCARD);
            ID3D12CommandQueue_Release(Queue);
        }
        ID3D12Device_Release(Device12);
    }
    IDXGIFactory2_Release(Factory);
    CloseHandle(NeverSeen);
}
