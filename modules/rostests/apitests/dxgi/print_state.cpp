/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what PrintWindow copies of protected, minimized and hidden windows
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dwmapi.h>
#include <stdio.h>

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif
#ifndef WS_EX_NOREDIRECTIONBITMAP
#define WS_EX_NOREDIRECTIONBITMAP 0x00200000L
#endif
#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

#define CLIENT_SIZE 200
#define UNTOUCHED RGB(0, 0, 255)
#define PAINTED RGB(255, 0, 0)
#define PRESENTED RGB(0, 255, 0)

typedef HRESULT (WINAPI *PFN_FLUSH)(void);
typedef HRESULT (WINAPI *PFN_SET_ATTRIBUTE)(HWND, DWORD, const void *, DWORD);

enum STATE
{
    Plain,
    Monitor,
    Exclude,
    Unprotected,
    Minimized,
    Hidden,
    Empty,
    StateCount,
};

static const char *const StateNames[] = {"plain", "monitor", "exclude", "unprotected", "minimized", "hidden", "empty"};

static PFN_FLUSH Flush;
static ID3D11Device *Device;
static ID3D11DeviceContext *Context;
static IDXGIFactory2 *Factory;

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_ERASEBKGND)
    {
        RECT Rect;
        HBRUSH Brush = CreateSolidBrush(PAINTED);

        GetClientRect(Window, &Rect);
        FillRect((HDC)WParam, &Rect, Brush);
        DeleteObject(Brush);
        return TRUE;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static void Settle(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    ok(Flush() == S_OK, "DwmFlush failed\n");
}

static COLORREF Expect(STATE State, BOOL Bare, BOOL Foreign, UINT Flags, BOOL *Succeeds)
{
    const COLORREF Black = RGB(0, 0, 0);

    *Succeeds = TRUE;
    switch (State)
    {
        case Monitor:
        case Exclude:
            if (Bare || (Flags & PW_RENDERFULLCONTENT))
                return Black;
            return Foreign ? UNTOUCHED : PAINTED;
        case Minimized:
            *Succeeds = Flags != (PW_CLIENTONLY | PW_RENDERFULLCONTENT);
            return UNTOUCHED;
        case Hidden:
            return Black;
        case Empty:
            *Succeeds = !(Flags & PW_RENDERFULLCONTENT);
            return UNTOUCHED;
        default:
            return (Flags & PW_RENDERFULLCONTENT) ? PRESENTED : Bare ? Black : PAINTED;
    }
}

static void CheckPrint(HWND Window, STATE State, BOOL Bare, BOOL Foreign)
{
    RECT All = {0, 0, 400, 400};
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, All.right, All.bottom);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    HBRUSH Brush = CreateSolidBrush(UNTOUCHED);

    for (UINT Flags = 0; Flags <= (PW_CLIENTONLY | PW_RENDERFULLCONTENT); ++Flags)
    {
        COLORREF Color, Expected;
        BOOL Result, Succeeds;

        FillRect(Memory, &All, Brush);
        Expected = Expect(State, Bare, Foreign, Flags, &Succeeds);
        Result = PrintWindow(Window, Memory, Flags);
        ok(Result == Succeeds, "%s, bare %d, foreign %d, flags %u: PrintWindow gives %d\n", StateNames[State], Bare,
           Foreign, Flags, Result);
        Color = GetPixel(Memory, CLIENT_SIZE / 2, CLIENT_SIZE / 2);
        ok(Color == Expected, "%s, bare %d, foreign %d, flags %u: the pixel is %06lx, expected %06lx\n",
           StateNames[State], Bare, Foreign, Flags, Color, Expected);
    }
    DeleteObject(Brush);
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}

static void CheckForeignPrint(HWND Window, STATE State, BOOL Bare)
{
    STARTUPINFOA Startup = {sizeof(Startup)};
    PROCESS_INFORMATION Process;
    char Path[MAX_PATH], Command[MAX_PATH + 64];
    DWORD Code = ~0u;

    GetModuleFileNameA(NULL, Path, ARRAYSIZE(Path));
    sprintf(Command, "\"%s\" print_state %lx %d %d", Path, (ULONG)(ULONG_PTR)Window, State, Bare);
    if (!CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "CreateProcessA failed: %lu\n", GetLastError());
        return;
    }
    while (MsgWaitForMultipleObjects(1, &Process.hProcess, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        MSG Message;

        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    GetExitCodeProcess(Process.hProcess, &Code);
    ok(Code == 0, "%s, bare %d: %lu checks failed in the other process\n", StateNames[State], Bare, Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

static void TestState(STATE State, BOOL Bare)
{
    const FLOAT Green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    PFN_SET_ATTRIBUTE SetAttribute = (PFN_SET_ATTRIBUTE)GetProcAddress(GetModuleHandleW(L"dwmapi.dll"),
                                                                       "DwmSetWindowAttribute");
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    IDXGISwapChain1 *Chain = NULL;
    BOOL NoTransitions = TRUE;
    HRESULT Result;
    HWND Window;

    Window = CreateWindowExW(WS_EX_TOPMOST | (Bare ? WS_EX_NOREDIRECTIONBITMAP : 0), L"PrintState", L"Print state",
                             WS_POPUP, 100, 100, CLIENT_SIZE, CLIENT_SIZE, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (Window == NULL)
        return;
    SetAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransitions, sizeof(NoTransitions));
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    Desc.Width = Desc.Height = CLIENT_SIZE;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    Result = Factory->CreateSwapChainForHwnd(Device, Window, &Desc, NULL, NULL, &Chain);
    ok(Result == S_OK, "CreateSwapChainForHwnd gives %08lx\n", Result);
    for (int Frame = 0; Chain != NULL && Frame < 3; ++Frame)
    {
        ID3D11Texture2D *Buffer = NULL;
        ID3D11RenderTargetView *View = NULL;

        Chain->GetBuffer(0, IID_ID3D11Texture2D, (void **)&Buffer);
        Device->CreateRenderTargetView(Buffer, NULL, &View);
        Context->ClearRenderTargetView(View, Green);
        View->Release();
        Buffer->Release();
        Result = Chain->Present(1, 0);
        ok(Result == S_OK, "Present gives %08lx\n", Result);
        Settle();
    }
    if (State == Monitor || State == Unprotected)
        ok(SetWindowDisplayAffinity(Window, WDA_MONITOR), "SetWindowDisplayAffinity failed: %lu\n", GetLastError());
    if (State == Exclude)
        ok(SetWindowDisplayAffinity(Window, WDA_EXCLUDEFROMCAPTURE), "SetWindowDisplayAffinity failed: %lu\n",
           GetLastError());
    Settle();
    if (State == Unprotected)
        ok(SetWindowDisplayAffinity(Window, WDA_NONE), "SetWindowDisplayAffinity failed: %lu\n", GetLastError());
    if (State == Minimized)
        ShowWindow(Window, SW_MINIMIZE);
    if (State == Hidden)
        ShowWindow(Window, SW_HIDE);
    if (State == Empty)
        SetWindowPos(Window, NULL, 0, 0, CLIENT_SIZE, 0, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    Settle();
    Settle();
    if (Chain != NULL)
    {
        CheckPrint(Window, State, Bare, FALSE);
        CheckForeignPrint(Window, State, Bare);
        CheckPrint(Window, State, Bare, FALSE);
        Chain->Release();
    }
    Context->ClearState();
    Context->Flush();
    DestroyWindow(Window);
    Settle();
}

START_TEST(print_state)
{
    PFN_D3D11_CREATE_DEVICE CreateDevice;
    IDXGIDevice *DxgiDevice = NULL;
    IDXGIAdapter *Adapter = NULL;
    WNDCLASSW Class = {};
    HRESULT Result;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 5)
    {
        CheckPrint((HWND)(LONG_PTR)(LONG)strtoul(Arguments[2], NULL, 16), (STATE)atoi(Arguments[3]),
                   atoi(Arguments[4]), TRUE);
        return;
    }
    Flush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    if (Flush == NULL || Flush() != S_OK)
    {
        skip("The desktop is not composed\n");
        return;
    }
    CreateDevice = (PFN_D3D11_CREATE_DEVICE)GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice");
    ok(CreateDevice != NULL, "D3D11CreateDevice is missing\n");
    if (CreateDevice == NULL)
        return;
    Result = CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                          D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(Result))
        Result = CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                              D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok(Result == S_OK, "D3D11CreateDevice gives %08lx\n", Result);
    if (FAILED(Result))
        return;
    Device->QueryInterface(IID_IDXGIDevice, (void **)&DxgiDevice);
    DxgiDevice->GetAdapter(&Adapter);
    Result = Adapter->GetParent(IID_IDXGIFactory2, (void **)&Factory);
    ok(Result == S_OK, "GetParent gives %08lx\n", Result);
    Adapter->Release();
    DxgiDevice->Release();
    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"PrintState";
    RegisterClassW(&Class);
    if (Factory != NULL)
    {
        for (int State = Plain; State < StateCount; ++State)
        {
            TestState((STATE)State, FALSE);
            TestState((STATE)State, TRUE);
        }
        Factory->Release();
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    Context->Release();
    Device->Release();
}
