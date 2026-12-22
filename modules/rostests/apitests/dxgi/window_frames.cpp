/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test frames presented to hidden windows and to windows of another process
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <stdio.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>

#define WIDTH 160
#define HEIGHT 120
#define COMPOSED_FRAMES 60

typedef HRESULT (WINAPI *DWM_FLUSH)(void);

static const COLORREF Magenta = RGB(255, 0, 255);
static const COLORREF Green = RGB(0, 255, 0);
static const float MagentaColor[4] = { 1.0f, 0.0f, 1.0f, 1.0f };
static const float GreenColor[4] = { 0.0f, 1.0f, 0.0f, 1.0f };

struct Presenter
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    IDXGIFactory2 *Factory;

    Presenter() : Device(NULL), Context(NULL), Factory(NULL)
    {
        HMODULE Runtime = LoadLibraryW(L"d3d11.dll");
        PFN_D3D11_CREATE_DEVICE Create = Runtime ? reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(Runtime, "D3D11CreateDevice")) : NULL;
        IDXGIDevice *Dxgi = NULL;
        IDXGIAdapter *Adapter = NULL;

        if (!Create)
            return;
        if (FAILED(Create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context)))
            Create(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context);
        if (Device && SUCCEEDED(Device->QueryInterface(IID_PPV_ARGS(&Dxgi))) && SUCCEEDED(Dxgi->GetAdapter(&Adapter)))
            Adapter->GetParent(IID_PPV_ARGS(&Factory));
        if (Adapter) Adapter->Release();
        if (Dxgi) Dxgi->Release();
    }

    ~Presenter()
    {
        if (Factory) Factory->Release();
        if (Context) Context->Release();
        if (Device) Device->Release();
    }

    void Draw(IDXGISwapChain1 *Chain, const float *Color, HRESULT *Result)
    {
        ID3D11RenderTargetView *View = NULL;
        ID3D11Texture2D *Buffer = NULL;

        *Result = Chain->GetBuffer(0, IID_PPV_ARGS(&Buffer));
        if (Buffer)
            *Result = Device->CreateRenderTargetView(Buffer, NULL, &View);
        if (View)
        {
            Context->ClearRenderTargetView(View, Color);
            *Result = Chain->Present(0, 0);
            View->Release();
        }
        if (Buffer)
            Buffer->Release();
    }

    IDXGISwapChain1 *Present(HWND Window, DXGI_SWAP_EFFECT Effect, HRESULT *Result, const float *Color = MagentaColor)
    {
        DXGI_SWAP_CHAIN_DESC1 Desc = { WIDTH, HEIGHT, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, { 1, 0 }, DXGI_USAGE_RENDER_TARGET_OUTPUT,
                                       2, DXGI_SCALING_STRETCH, Effect, DXGI_ALPHA_MODE_UNSPECIFIED, 0 };
        IDXGISwapChain1 *Chain = NULL;

        *Result = Factory->CreateSwapChainForHwnd(Device, Window, &Desc, NULL, NULL, &Chain);
        if (Chain)
            Draw(Chain, Color, Result);
        return Chain;
    }
};

static HWND CreateTarget(BOOL Visible)
{
    return CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"static", L"window_frames", WS_POPUP | (Visible ? WS_VISIBLE : 0),
                           200, 200, WIDTH, HEIGHT, NULL, NULL, NULL, NULL);
}

static void DispatchAll(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

/* Looks at the screen after each of a number of composed frames */
static BOOL Reaches(DWM_FLUSH Flush, COLORREF Color)
{
    HDC Screen = GetDC(NULL);
    BOOL Found = FALSE;

    for (UINT Frame = 0; Frame < COMPOSED_FRAMES && !Found; ++Frame)
    {
        DispatchAll();
        if (FAILED(Flush()))
            break;
        Found = GetPixel(Screen, 200 + WIDTH / 2, 200 + HEIGHT / 2) == Color;
    }
    ReleaseDC(NULL, Screen);
    return Found;
}

static void TestHidden(Presenter &Source, DWM_FLUSH Flush, DXGI_SWAP_EFFECT Effect, BOOL Kept)
{
    HWND Window = CreateTarget(FALSE);
    IDXGISwapChain1 *Chain;
    HRESULT Hr;

    Chain = Source.Present(Window, Effect, &Hr);
    ok(Hr == S_OK, "effect %d: present to a hidden window %#lx\n", Effect, Hr);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    ok(Reaches(Flush, Magenta) == Kept, "effect %d: the frame of the hidden window is%s on the screen\n", Effect, Kept ? " not" : "");
    if (Chain)
        Chain->Release();
    Source.Context->Flush();
    DestroyWindow(Window);
}

static void TestHiddenDestroyed(Presenter &Source, DWM_FLUSH Flush, DXGI_SWAP_EFFECT Effect)
{
    HWND Window = CreateTarget(FALSE);
    IDXGISwapChain1 *Chain;
    HRESULT Hr;

    Chain = Source.Present(Window, Effect, &Hr);
    ok(Hr == S_OK, "effect %d: present to a hidden window that is destroyed %#lx\n", Effect, Hr);
    if (Chain)
        Chain->Release();
    Source.Context->Flush();
    DestroyWindow(Window);
    Window = CreateTarget(TRUE);
    ok(!Reaches(Flush, Magenta), "effect %d: the frame of a destroyed hidden window is shown in a new window\n", Effect);
    DestroyWindow(Window);
}

static void TestHiddenLatest(Presenter &Source, DWM_FLUSH Flush, DXGI_SWAP_EFFECT Effect)
{
    HWND Window = CreateTarget(FALSE);
    IDXGISwapChain1 *Chain;
    HRESULT Hr;

    Chain = Source.Present(Window, Effect, &Hr);
    ok(Hr == S_OK, "effect %d: first present to a hidden window %#lx\n", Effect, Hr);
    if (Chain)
    {
        Source.Draw(Chain, GreenColor, &Hr);
        ok(Hr == S_OK, "effect %d: second present to a hidden window %#lx\n", Effect, Hr);
    }
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    ok(Reaches(Flush, Green), "effect %d: the last frame of the hidden window is not on the screen\n", Effect);
    if (Chain)
        Chain->Release();
    Source.Context->Flush();
    DestroyWindow(Window);
}

static void TestHiddenMinimized(Presenter &Source, DWM_FLUSH Flush, DXGI_SWAP_EFFECT Effect)
{
    HWND Window = CreateTarget(FALSE);
    IDXGISwapChain1 *Chain;
    HRESULT Hr;

    Chain = Source.Present(Window, Effect, &Hr);
    ok(Hr == S_OK, "effect %d: present to a hidden window shown minimized %#lx\n", Effect, Hr);
    ShowWindow(Window, SW_SHOWMINNOACTIVE);
    DispatchAll();
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    ok(Reaches(Flush, Magenta), "effect %d: the frame of a hidden window shown minimized is lost after restoring it\n", Effect);
    if (Chain)
        Chain->Release();
    Source.Context->Flush();
    DestroyWindow(Window);
}

static void TestHiddenAgain(Presenter &Source, DWM_FLUSH Flush, DXGI_SWAP_EFFECT Effect)
{
    HWND Window = CreateTarget(TRUE);
    IDXGISwapChain1 *Chain;
    HRESULT Hr;

    Chain = Source.Present(Window, Effect, &Hr);
    ok(Hr == S_OK, "effect %d: present to a shown window %#lx\n", Effect, Hr);
    ok(Reaches(Flush, Magenta), "effect %d: the frame of a shown window is not on the screen\n", Effect);
    ShowWindow(Window, SW_HIDE);
    DispatchAll();
    ok(SUCCEEDED(Flush()), "effect %d: DwmFlush with the window hidden failed\n", Effect);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    ok(Reaches(Flush, Magenta), "effect %d: the frame is lost after hiding and showing the window\n", Effect);
    if (Chain)
        Chain->Release();
    Source.Context->Flush();
    DestroyWindow(Window);
}

static int RunChild(char **Argv)
{
    HWND Window = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(_strtoui64(Argv[3], NULL, 16)));
    HANDLE Ready = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(_strtoui64(Argv[4], NULL, 16)));
    HANDLE Done = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(_strtoui64(Argv[5], NULL, 16)));
    Presenter Source;
    IDXGISwapChain1 *Chain;
    HRESULT Hr = E_FAIL;

    if (!Source.Factory)
        return 2;
    Chain = Source.Present(Window, static_cast<DXGI_SWAP_EFFECT>(atoi(Argv[6])), &Hr);
    SetEvent(Ready);
    WaitForSingleObject(Done, INFINITE);
    if (Chain)
        Chain->Release();
    return Hr == S_OK ? 0 : 3;
}

static BOOL StartChild(char *Command, BOOL Low, PROCESS_INFORMATION *Info)
{
    SID_IDENTIFIER_AUTHORITY Authority = SECURITY_MANDATORY_LABEL_AUTHORITY;
    HANDLE Token = NULL, Copy = NULL;
    TOKEN_MANDATORY_LABEL Label = {};
    STARTUPINFOA Startup = {};
    BOOL Ret = FALSE;

    Startup.cb = sizeof(Startup);
    if (!Low)
        return CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, Info);
    Label.Label.Attributes = SE_GROUP_INTEGRITY;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Token) &&
        DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenPrimary, &Copy) &&
        AllocateAndInitializeSid(&Authority, 1, SECURITY_MANDATORY_LOW_RID, 0, 0, 0, 0, 0, 0, 0, &Label.Label.Sid) &&
        SetTokenInformation(Copy, TokenIntegrityLevel, &Label, sizeof(Label)))
    {
        Ret = CreateProcessAsUserA(Copy, NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, Info);
    }
    if (Label.Label.Sid) FreeSid(Label.Label.Sid);
    if (Copy) CloseHandle(Copy);
    if (Token) CloseHandle(Token);
    return Ret;
}

static void TestForeign(DWM_FLUSH Flush, DXGI_SWAP_EFFECT Effect, BOOL Low, BOOL Allowed, BOOL Hidden = FALSE)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    HANDLE Ready = CreateEventW(&Inherit, TRUE, FALSE, NULL), Done = CreateEventW(&Inherit, TRUE, FALSE, NULL), Objects[2];
    HWND Window = CreateTarget(!Hidden);
    PROCESS_INFORMATION Info = {};
    char Command[MAX_PATH + 96];
    DWORD Wait, Code = ~0u;
    char **Argv;

    winetest_get_mainargs(&Argv);
    snprintf(Command, sizeof(Command), "\"%s\" window_frames child %Ix %Ix %Ix %d", Argv[0], reinterpret_cast<ULONG_PTR>(Window),
             reinterpret_cast<ULONG_PTR>(Ready), reinterpret_cast<ULONG_PTR>(Done), Effect);
    ok(StartChild(Command, Low, &Info), "low %d: CreateProcess: %lu\n", Low, GetLastError());
    if (Info.hProcess)
    {
        Objects[0] = Ready;
        Objects[1] = Info.hProcess;
        while ((Wait = MsgWaitForMultipleObjects(2, Objects, FALSE, INFINITE, QS_ALLINPUT)) == WAIT_OBJECT_0 + 2)
            DispatchAll();
        ok(Wait == WAIT_OBJECT_0, "low %d effect %d: the other process ended early\n", Low, Effect);
        if (Hidden)
            ShowWindow(Window, SW_SHOWNOACTIVATE);
        ok(Reaches(Flush, Magenta) == Allowed, "low %d effect %d hidden %d: the frame of the other process is%s on the screen\n", Low, Effect,
           Hidden, Allowed ? " not" : "");
        SetEvent(Done);
        while (MsgWaitForMultipleObjects(1, &Info.hProcess, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
            DispatchAll();
        GetExitCodeProcess(Info.hProcess, &Code);
        ok(Code == 0 || !Allowed, "low %d effect %d: the other process returned %lu\n", Low, Effect, Code);
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }
    CloseHandle(Ready);
    CloseHandle(Done);
    DestroyWindow(Window);
}

START_TEST(window_frames)
{
    HMODULE Dwm = LoadLibraryW(L"dwmapi.dll");
    DWM_FLUSH Flush = Dwm ? reinterpret_cast<DWM_FLUSH>(GetProcAddress(Dwm, "DwmFlush")) : NULL;
    char **Argv;

    if (winetest_get_mainargs(&Argv) > 6 && !strcmp(Argv[2], "child"))
        ExitProcess(RunChild(Argv));
    if (!Flush || FAILED(Flush()))
    {
        skip("The desktop is not composed\n");
        return;
    }
    {
        Presenter Source;

        ok(Source.Factory != NULL, "Direct3D 11 is unavailable\n");
        if (!Source.Factory)
            return;
        TestHidden(Source, Flush, DXGI_SWAP_EFFECT_FLIP_DISCARD, TRUE);
        TestHidden(Source, Flush, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, TRUE);
        TestHidden(Source, Flush, DXGI_SWAP_EFFECT_DISCARD, FALSE);
        TestHiddenDestroyed(Source, Flush, DXGI_SWAP_EFFECT_FLIP_DISCARD);
        TestHiddenLatest(Source, Flush, DXGI_SWAP_EFFECT_FLIP_DISCARD);
        TestHiddenLatest(Source, Flush, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL);
        TestHiddenMinimized(Source, Flush, DXGI_SWAP_EFFECT_FLIP_DISCARD);
        TestHiddenAgain(Source, Flush, DXGI_SWAP_EFFECT_FLIP_DISCARD);
    }
    TestForeign(Flush, DXGI_SWAP_EFFECT_FLIP_DISCARD, FALSE, TRUE);
    TestForeign(Flush, DXGI_SWAP_EFFECT_DISCARD, FALSE, TRUE);
    TestForeign(Flush, DXGI_SWAP_EFFECT_FLIP_DISCARD, TRUE, FALSE);
    TestForeign(Flush, DXGI_SWAP_EFFECT_DISCARD, TRUE, TRUE);
    TestForeign(Flush, DXGI_SWAP_EFFECT_FLIP_DISCARD, FALSE, TRUE, TRUE);
}
