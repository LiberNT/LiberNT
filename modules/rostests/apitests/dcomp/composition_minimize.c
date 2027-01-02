/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests that a composition-only window keeps its content through minimize and restore
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <strsafe.h>

typedef HRESULT (WINAPI *PD3D11CREATEDEVICE)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT,
                                             const D3D_FEATURE_LEVEL *, UINT, UINT, ID3D11Device **,
                                             D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);
typedef HRESULT (WINAPI *PDCOMPOSITIONCREATEDEVICE)(IDXGIDevice *, REFIID, void **);

#define WINDOW_X 120
#define WINDOW_Y 80
#define WINDOW_WIDTH 420
#define WINDOW_HEIGHT 320
#define HANG_GUARD_MS 10000

static BOOL
IsRed(
    _In_ COLORREF Color)
{
    return GetRValue(Color) >= 200 && GetGValue(Color) <= 60 && GetBValue(Color) <= 60;
}

static BOOL
IsBlack(
    _In_ COLORREF Color)
{
    return GetRValue(Color) <= 8 && GetGValue(Color) <= 8 && GetBValue(Color) <= 8;
}

static COLORREF
ScreenPixel(
    _In_ int X,
    _In_ int Y)
{
    COLORREF Color;
    HDC Screen;

    Screen = GetDC(NULL);
    Color = GetPixel(Screen, X, Y);
    ReleaseDC(NULL, Screen);
    return Color;
}

static void
DrainMessages(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

typedef BOOL (*PIXEL_TEST)(COLORREF Color, COLORREF Reference);

static BOOL
PixelRed(
    _In_ COLORREF Color,
    _In_ COLORREF Reference)
{
    UNREFERENCED_PARAMETER(Reference);
    return IsRed(Color);
}

static BOOL
PixelUncovered(
    _In_ COLORREF Color,
    _In_ COLORREF Reference)
{
    return !IsRed(Color) && (IsBlack(Reference) || !IsBlack(Color));
}

static BOOL
PixelBelow(
    _In_ COLORREF Color,
    _In_ COLORREF Reference)
{
    UNREFERENCED_PARAMETER(Reference);
    return GetGValue(Color) >= 120 && GetRValue(Color) <= 60 && GetBValue(Color) <= 60;
}

static COLORREF
WaitForPixel(
    _In_ int X,
    _In_ int Y,
    _In_ PIXEL_TEST Test,
    _In_ COLORREF Reference)
{
    DWORD Start = GetTickCount();
    COLORREF Color;

    for (;;)
    {
        Color = ScreenPixel(X, Y);
        if (Test(Color, Reference) || GetTickCount() - Start >= HANG_GUARD_MS)
            return Color;
        DrainMessages();
        Sleep(10);
    }
}

static IDCompositionDevice *ClearComposition;
static IDCompositionVisual *ClearVisual;

typedef struct
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    IDXGIDevice *DxgiDevice;
    IDXGIAdapter *Adapter;
    IDXGIFactory2 *Factory;
    IDXGISwapChain1 *SwapChain;
    ID3D11Texture2D *Buffer;
    ID3D11RenderTargetView *View;
    IDCompositionDevice *Composition;
    IDCompositionTarget *Target;
    IDCompositionVisual *Visual;
    IDCompositionSurface *Surface;
} MINIMIZE_COMPOSITION;

static LRESULT CALLBACK
MinimizeWindowProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (Message == WM_SIZE && wParam == SIZE_MINIMIZED && ClearComposition && ClearVisual)
    {
        IDCompositionVisual_SetContent(ClearVisual, NULL);
        IDCompositionDevice_Commit(ClearComposition);
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
ReleaseComposition(
    _Inout_ MINIMIZE_COMPOSITION *State)
{
    if (State->Visual)
        IDCompositionVisual_Release(State->Visual);
    if (State->Surface)
        IDCompositionSurface_Release(State->Surface);
    if (State->Target)
        IDCompositionTarget_Release(State->Target);
    if (State->Composition)
        IDCompositionDevice_Release(State->Composition);
    if (State->View)
        ID3D11RenderTargetView_Release(State->View);
    if (State->Buffer)
        ID3D11Texture2D_Release(State->Buffer);
    if (State->SwapChain)
        IDXGISwapChain1_Release(State->SwapChain);
    if (State->Factory)
        IDXGIFactory2_Release(State->Factory);
    if (State->Adapter)
        IDXGIAdapter_Release(State->Adapter);
    if (State->DxgiDevice)
        IDXGIDevice_Release(State->DxgiDevice);
    if (State->Context)
        ID3D11DeviceContext_Release(State->Context);
    if (State->Device)
        ID3D11Device_Release(State->Device);
    ZeroMemory(State, sizeof(*State));
}

static HRESULT
CreateRedComposition(
    _In_ HWND TargetWindow,
    _In_ UINT Width,
    _In_ UINT Height,
    _In_ BOOL UseSurface,
    _Out_ MINIMIZE_COMPOSITION *State,
    _Out_ BOOL *Unavailable)
{
    ID3D11RenderTargetView *SurfaceView = NULL;
    ID3D11Texture2D *SurfaceTexture = NULL;
    POINT Offset;
    static const float Red[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    DXGI_SWAP_CHAIN_DESC1 Desc = {0};
    PDCOMPOSITIONCREATEDEVICE CreateComposition;
    PD3D11CREATEDEVICE CreateDevice;
    HMODULE D3d11, Dcomp;
    HRESULT hr;

    ZeroMemory(State, sizeof(*State));
    *Unavailable = TRUE;
    D3d11 = LoadLibraryW(L"d3d11.dll");
    Dcomp = LoadLibraryW(L"dcomp.dll");
    CreateDevice = D3d11 ? (PD3D11CREATEDEVICE)GetProcAddress(D3d11, "D3D11CreateDevice") : NULL;
    CreateComposition = Dcomp ? (PDCOMPOSITIONCREATEDEVICE)GetProcAddress(Dcomp, "DCompositionCreateDevice") : NULL;
    if (!CreateDevice || !CreateComposition)
        return E_NOINTERFACE;
    hr = CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                      D3D11_SDK_VERSION, &State->Device, NULL, &State->Context);
    if (FAILED(hr))
        return hr;
    *Unavailable = FALSE;

    hr = ID3D11Device_QueryInterface(State->Device, &IID_IDXGIDevice, (void **)&State->DxgiDevice);
    if (SUCCEEDED(hr))
        hr = IDXGIDevice_GetAdapter(State->DxgiDevice, &State->Adapter);
    if (SUCCEEDED(hr))
        hr = IDXGIAdapter_GetParent(State->Adapter, &IID_IDXGIFactory2, (void **)&State->Factory);
    ok(hr == S_OK, "IDXGIFactory2 lookup failed, hr %#lx\n", hr);
    if (SUCCEEDED(hr) && !UseSurface)
    {
        Desc.Width = Width;
        Desc.Height = Height;
        Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        Desc.SampleDesc.Count = 1;
        Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        Desc.BufferCount = 2;
        Desc.Scaling = DXGI_SCALING_STRETCH;
        Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        Desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        hr = IDXGIFactory2_CreateSwapChainForComposition(State->Factory, (IUnknown *)State->Device, &Desc, NULL,
                                                         &State->SwapChain);
        ok(hr == S_OK, "CreateSwapChainForComposition failed, hr %#lx\n", hr);
    }
    if (SUCCEEDED(hr) && !UseSurface)
        hr = IDXGISwapChain1_GetBuffer(State->SwapChain, 0, &IID_ID3D11Texture2D, (void **)&State->Buffer);
    if (SUCCEEDED(hr) && !UseSurface)
        hr = ID3D11Device_CreateRenderTargetView(State->Device, (ID3D11Resource *)State->Buffer, NULL, &State->View);
    if (SUCCEEDED(hr))
        hr = CreateComposition(State->DxgiDevice, &IID_IDCompositionDevice, (void **)&State->Composition);
    if (SUCCEEDED(hr) && UseSurface)
    {
        hr = IDCompositionDevice_CreateSurface(State->Composition, Width, Height, DXGI_FORMAT_B8G8R8A8_UNORM,
                                               DXGI_ALPHA_MODE_PREMULTIPLIED, &State->Surface);
        ok(hr == S_OK, "CreateSurface failed, hr %#lx\n", hr);
        if (SUCCEEDED(hr))
            hr = IDCompositionSurface_BeginDraw(State->Surface, NULL, &IID_ID3D11Texture2D,
                                                (void **)&SurfaceTexture, &Offset);
        ok(hr == S_OK, "BeginDraw failed, hr %#lx\n", hr);
        if (SUCCEEDED(hr))
            hr = ID3D11Device_CreateRenderTargetView(State->Device, (ID3D11Resource *)SurfaceTexture, NULL,
                                                     &SurfaceView);
        if (SUCCEEDED(hr))
        {
            ID3D11DeviceContext_ClearRenderTargetView(State->Context, SurfaceView, Red);
            hr = IDCompositionSurface_EndDraw(State->Surface);
            ok(hr == S_OK, "EndDraw failed, hr %#lx\n", hr);
        }
        if (SurfaceView)
            ID3D11RenderTargetView_Release(SurfaceView);
        if (SurfaceTexture)
            ID3D11Texture2D_Release(SurfaceTexture);
    }
    if (SUCCEEDED(hr))
        hr = IDCompositionDevice_CreateTargetForHwnd(State->Composition, TargetWindow, TRUE, &State->Target);
    if (SUCCEEDED(hr))
        hr = IDCompositionDevice_CreateVisual(State->Composition, &State->Visual);
    if (SUCCEEDED(hr))
        hr = IDCompositionVisual_SetContent(State->Visual, UseSurface ? (IUnknown *)State->Surface :
                                                                        (IUnknown *)State->SwapChain);
    if (SUCCEEDED(hr))
        hr = IDCompositionTarget_SetRoot(State->Target, State->Visual);
    if (SUCCEEDED(hr) && !UseSurface)
    {
        ID3D11DeviceContext_ClearRenderTargetView(State->Context, State->View, Red);
        hr = IDXGISwapChain1_Present(State->SwapChain, 0, 0);
    }
    if (SUCCEEDED(hr))
        hr = IDCompositionDevice_Commit(State->Composition);
    ok(hr == S_OK, "composition setup failed, hr %#lx\n", hr);
    if (SUCCEEDED(hr))
        IDCompositionDevice_WaitForCommitCompletion(State->Composition);
    return hr;
}

static HWND
CreateChildTarget(
    _In_ HWND Parent,
    _In_ const RECT *Client)
{
    HWND Child;

    Child = CreateWindowExW(WS_EX_NOPARENTNOTIFY | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOREDIRECTIONBITMAP,
                            L"static", NULL, WS_CHILD | WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                            0, 0, Client->right - Client->left, Client->bottom - Client->top,
                            Parent, NULL, GetModuleHandleW(NULL), NULL);
    ok(Child != NULL, "child target creation failed, error %lu\n", GetLastError());
    return Child;
}

static BOOL
PumpUntil(
    _In_ HANDLE Handle,
    _In_ DWORD Milliseconds)
{
    DWORD Start = GetTickCount();
    DWORD Wait;
    MSG Message;

    for (;;)
    {
        DWORD Elapsed = GetTickCount() - Start;

        if (Elapsed >= Milliseconds)
            return FALSE;
        Wait = MsgWaitForMultipleObjects(1, &Handle, FALSE, Milliseconds - Elapsed, QS_ALLINPUT);
        if (Wait == WAIT_OBJECT_0)
            return TRUE;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
    }
}

/* An opaque window of known colour under the corner: the area a minimized
 * window leaves must show it, whatever else the desktop holds there. Being
 * next in z-order, it is also the window the minimize activates. */
static HWND
CreateBelowWindow(VOID)
{
    WNDCLASSW Class = {0};
    HWND Below;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"CompositionMinimizeBelow";
    if (!GetClassInfoW(Class.hInstance, Class.lpszClassName, &Class))
    {
        Class.hbrBackground = CreateSolidBrush(RGB(0, 160, 0));
        RegisterClassW(&Class);
    }
    /* Topmost, like the window above it, so that no other program's window covers the test */
    Below = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, NULL, WS_POPUP,
                            WINDOW_X - 20, WINDOW_Y + WINDOW_HEIGHT - 60, 120, 80, NULL, NULL, Class.hInstance, NULL);
    ok(Below != NULL, "CreateWindowExW (below) failed, error %lu\n", GetLastError());
    if (Below)
    {
        ShowWindow(Below, SW_SHOWNOACTIVATE);
        UpdateWindow(Below);
        DrainMessages();
    }
    return Below;
}

static HWND
CreateMinimizeWindow(VOID)
{
    WNDCLASSW Class = {0};
    HWND Window;

    Class.lpfnWndProc = MinimizeWindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (PCWSTR)IDC_ARROW);
    Class.lpszClassName = L"CompositionMinimize";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP, Class.lpszClassName, L"composition minimize",
                             WS_OVERLAPPEDWINDOW | WS_VISIBLE, WINDOW_X, WINDOW_Y, WINDOW_WIDTH, WINDOW_HEIGHT,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Window)
    {
        SetForegroundWindow(Window);
        DrainMessages();
    }
    return Window;
}

static void
CheckMinimizeRestore(
    _In_ HWND Window,
    _In_ COLORREF CornerBefore,
    _In_ BOOL ClearOnMinimize,
    _In_ BOOL PresentAfter,
    _In_opt_ MINIMIZE_COMPOSITION *State)
{
    static const float Black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    POINT Center, Corner;
    COLORREF Color;
    RECT Client;
    ULONG Present;

    GetClientRect(Window, &Client);
    Center.x = (Client.left + Client.right) / 2;
    Center.y = (Client.top + Client.bottom) / 2;
    ClientToScreen(Window, &Center);
    Corner.x = WINDOW_X + 12;
    Corner.y = WINDOW_Y + WINDOW_HEIGHT - 12;

    Color = WaitForPixel(Center.x, Center.y, PixelRed, 0);
    ok(IsRed(Color), "client pixel before minimize is %#lx\n", Color);

    if (ClearOnMinimize && State != NULL)
    {
        ClearComposition = State->Composition;
        ClearVisual = State->Visual;
    }
    ShowWindow(Window, SW_MINIMIZE);
    for (Present = 0; PresentAfter && State != NULL && Present < 3; ++Present)
    {
        ID3D11DeviceContext_ClearRenderTargetView(State->Context, State->View, Black);
        IDXGISwapChain1_Present(State->SwapChain, 0, 0);
    }
    /* TODO: pin that the minimize animation composes the pre-minimize content and no frame presented after the minimize, without sampling the screen over time */
    /* The minimize animation still covers the corner for its first frames. */
    Color = WaitForPixel(Corner.x, Corner.y, PixelBelow(CornerBefore, 0) ? PixelBelow : PixelUncovered, CornerBefore);
    ok(!IsRed(Color), "minimized window still covers the corner, pixel %#lx\n", Color);
    ok(IsBlack(CornerBefore) || !IsBlack(Color), "the area the window left was composed black, pixel %#lx\n", Color);
    ok(!PixelBelow(CornerBefore, 0) || PixelBelow(Color, 0), "the area the window left shows %#lx, not the window below\n", Color);

    ClearComposition = NULL;
    ClearVisual = NULL;
    if (!ClearOnMinimize && !PresentAfter)
    {
        ShowWindow(Window, SW_RESTORE);
        Color = WaitForPixel(Center.x, Center.y, PixelRed, 0);
        ok(IsRed(Color), "client pixel after restore without a new present is %#lx\n", Color);
    }
}

static void
TestMinimize(
    _In_ BOOL ChildTarget,
    _In_ BOOL ClearOnMinimize,
    _In_ BOOL UseSurface,
    _In_ BOOL PresentAfter)
{
    MINIMIZE_COMPOSITION State;
    COLORREF CornerBefore;
    BOOL Unavailable;
    RECT Client;
    HWND Window, TargetWindow, Below;
    HRESULT hr;

    Below = CreateBelowWindow();
    CornerBefore = WaitForPixel(WINDOW_X + 12, WINDOW_Y + WINDOW_HEIGHT - 12, PixelBelow, 0);
    if (!PixelBelow(CornerBefore, 0))
    {
        POINT Corner = {WINDOW_X + 12, WINDOW_Y + WINDOW_HEIGHT - 12};
        WCHAR ClassName[64] = L"";

        GetClassNameW(WindowFromPoint(Corner), ClassName, ARRAYSIZE(ClassName));
        trace("the corner is covered by a %ls window\n", ClassName);
    }
    ok(PixelBelow(CornerBefore, 0), "the window below the corner shows %#lx\n", CornerBefore);
    Window = CreateMinimizeWindow();
    if (!Window)
    {
        if (Below)
            DestroyWindow(Below);
        return;
    }
    GetClientRect(Window, &Client);
    TargetWindow = Window;
    if (ChildTarget)
    {
        TargetWindow = CreateChildTarget(Window, &Client);
        if (!TargetWindow)
        {
            DestroyWindow(Window);
            if (Below)
                DestroyWindow(Below);
            return;
        }
        DrainMessages();
    }

    winetest_push_context("child %d clear %d surface %d present after %d", ChildTarget, ClearOnMinimize, UseSurface,
                          PresentAfter);
    hr = CreateRedComposition(TargetWindow, Client.right - Client.left, Client.bottom - Client.top, UseSurface,
                              &State, &Unavailable);
    if (Unavailable)
    {
        skip("d3d11 or dcomp is unavailable, hr %#lx\n", hr);
        ReleaseComposition(&State);
        DestroyWindow(Window);
        if (Below)
            DestroyWindow(Below);
        winetest_pop_context();
        return;
    }
    if (SUCCEEDED(hr))
        CheckMinimizeRestore(Window, CornerBefore, ClearOnMinimize, PresentAfter, &State);
    ReleaseComposition(&State);
    DestroyWindow(Window);
    if (Below)
        DestroyWindow(Below);
    winetest_pop_context();
}

static void
RunCompositionChildProcess(
    _In_ HWND Parent)
{
    MINIMIZE_COMPOSITION State;
    WCHAR Name[64];
    HANDLE Ready, Done;
    BOOL Unavailable;
    RECT Client;
    HWND Child;
    HRESULT hr;

    StringCchPrintfW(Name, ARRAYSIZE(Name), L"CompositionMinimizeReady%Iu", (ULONG_PTR)Parent);
    Ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, Name);
    StringCchPrintfW(Name, ARRAYSIZE(Name), L"CompositionMinimizeDone%Iu", (ULONG_PTR)Parent);
    Done = OpenEventW(SYNCHRONIZE, FALSE, Name);
    ok(Ready != NULL && Done != NULL, "the parent events are missing, error %lu\n", GetLastError());
    if (Ready == NULL || Done == NULL)
        return;

    GetClientRect(Parent, &Client);
    Child = CreateChildTarget(Parent, &Client);
    if (Child)
    {
        hr = CreateRedComposition(Child, Client.right - Client.left, Client.bottom - Client.top, FALSE, &State,
                                  &Unavailable);
        ok(!Unavailable, "d3d11 or dcomp is unavailable in the child process, hr %#lx\n", hr);
        SetEvent(Ready);
        ok(PumpUntil(Done, 30000), "the parent never finished\n");
        ReleaseComposition(&State);
        DestroyWindow(Child);
    }
    CloseHandle(Ready);
    CloseHandle(Done);
}

static void
TestMinimizeCrossProcess(VOID)
{
    PROCESS_INFORMATION Process;
    STARTUPINFOA Startup = {0};
    char Command[MAX_PATH + 64];
    char Path[MAX_PATH];
    WCHAR Name[64];
    COLORREF CornerBefore;
    HANDLE Ready, Done;
    HWND Window, Below;
    BOOL Started;

    Below = CreateBelowWindow();
    CornerBefore = WaitForPixel(WINDOW_X + 12, WINDOW_Y + WINDOW_HEIGHT - 12, PixelBelow, 0);
    ok(PixelBelow(CornerBefore, 0), "the window below the corner shows %#lx\n", CornerBefore);
    Window = CreateMinimizeWindow();
    if (!Window)
    {
        if (Below)
            DestroyWindow(Below);
        return;
    }
    StringCchPrintfW(Name, ARRAYSIZE(Name), L"CompositionMinimizeReady%Iu", (ULONG_PTR)Window);
    Ready = CreateEventW(NULL, TRUE, FALSE, Name);
    StringCchPrintfW(Name, ARRAYSIZE(Name), L"CompositionMinimizeDone%Iu", (ULONG_PTR)Window);
    Done = CreateEventW(NULL, TRUE, FALSE, Name);
    GetModuleFileNameA(NULL, Path, ARRAYSIZE(Path));
    StringCchPrintfA(Command, ARRAYSIZE(Command), "\"%s\" composition_minimize child %Iu", Path, (ULONG_PTR)Window);
    Startup.cb = sizeof(Startup);
    Started = CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
    ok(Started, "CreateProcessA failed, error %lu\n", GetLastError());
    if (Started)
    {
        if (PumpUntil(Ready, 20000))
            CheckMinimizeRestore(Window, CornerBefore, FALSE, FALSE, NULL);
        else
            ok(FALSE, "the child process never composed its window\n");
        SetEvent(Done);
        PumpUntil(Process.hProcess, 20000);
        winetest_wait_child_process(Process.hProcess);
        CloseHandle(Process.hProcess);
        CloseHandle(Process.hThread);
    }
    CloseHandle(Ready);
    CloseHandle(Done);
    DestroyWindow(Window);
    if (Below)
        DestroyWindow(Below);
}

START_TEST(composition_minimize)
{
    char **Argv;
    int Argc;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 4 && !strcmp(Argv[2], "child"))
    {
        RunCompositionChildProcess((HWND)(ULONG_PTR)_strtoui64(Argv[3], NULL, 10));
        return;
    }
    /* The test's own console can activate over the test area after the windows below are shown. */
    if (GetConsoleWindow())
        ShowWindow(GetConsoleWindow(), SW_SHOWMINNOACTIVE);
    TestMinimize(FALSE, FALSE, FALSE, FALSE);
    TestMinimize(TRUE, FALSE, FALSE, FALSE);
    TestMinimize(FALSE, TRUE, FALSE, FALSE);
    TestMinimize(FALSE, FALSE, TRUE, FALSE);
    TestMinimize(TRUE, FALSE, TRUE, FALSE);
    TestMinimize(TRUE, FALSE, FALSE, TRUE);
    TestMinimize(FALSE, FALSE, FALSE, TRUE);
    TestMinimizeCrossProcess();
}
