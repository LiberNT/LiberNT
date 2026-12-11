/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests WS_EX_NOREDIRECTIONBITMAP creation semantics and composition transparency
 * COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <dwmapi.h>

typedef HRESULT (WINAPI *PD3D11CREATEDEVICE)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT,
                                             const D3D_FEATURE_LEVEL *, UINT, UINT, ID3D11Device **,
                                             D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);
typedef HRESULT (WINAPI *PDCOMPOSITIONCREATEDEVICE)(IDXGIDevice *, REFIID, void **);

#define CHAIN_WIDTH 160
#define CHAIN_HEIGHT 48
#define BAND_WIDTH 48
#define BAND_B_X 56
#define BAND_C_X 112
#define VISUAL_X 8
#define VISUAL_Y 8

static LRESULT CALLBACK
NoRedirectionDefProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static LRESULT CALLBACK
NoRedirectionTopProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (Message == WM_ERASEBKGND)
    {
        RECT Rect;

        GetClientRect(Window, &Rect);
        FillRect((HDC)wParam, &Rect, (HBRUSH)GetStockObject(WHITE_BRUSH));
        return 1;
    }
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HBRUSH Brush;
        RECT Rect;

        BeginPaint(Window, &Paint);
        GetClientRect(Window, &Rect);
        Brush = CreateSolidBrush(RGB(0, 0, 255));
        FillRect(Paint.hdc, &Rect, Brush);
        DeleteObject(Brush);
        EndPaint(Window, &Paint);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static BOOL
ColorNear(
    _In_ COLORREF Color,
    _In_ BYTE Red,
    _In_ BYTE Green,
    _In_ BYTE Blue,
    _In_ BYTE Tolerance)
{
    int RedDelta = (int)GetRValue(Color) - Red;
    int GreenDelta = (int)GetGValue(Color) - Green;
    int BlueDelta = (int)GetBValue(Color) - Blue;

    return RedDelta >= -Tolerance && RedDelta <= Tolerance &&
           GreenDelta >= -Tolerance && GreenDelta <= Tolerance &&
           BlueDelta >= -Tolerance && BlueDelta <= Tolerance;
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

typedef BOOL (WINAPI *PSETPROCESSDPIAWARENESSCONTEXT)(DPI_AWARENESS_CONTEXT);

static void
UsePhysicalPixels(void)
{
    PSETPROCESSDPIAWARENESSCONTEXT SetAwareness;

    SetAwareness = (PSETPROCESSDPIAWARENESSCONTEXT)GetProcAddress(GetModuleHandleW(L"user32.dll"),
                                                                  "SetProcessDpiAwarenessContext");
    if (!SetAwareness || !SetAwareness(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
        SetProcessDPIAware();
}

START_TEST(noredirection_style)
{
    static const WCHAR ClassName[] = L"NoRedirectionStyle";
    WNDCLASSW Class = {0};
    DWORD NoRedirectionStyle, NormalStyle, LayeredStyle;
    DWORD PreviousStyle, ResultStyle, Error;
    HWND NoRedirection, Normal, Layered;
    ATOM ClassAtom;
    BOOL Success;
    HDC WindowDc;
    int Released;

    UsePhysicalPixels();
    Class.lpfnWndProc = NoRedirectionDefProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = ClassName;
    SetLastError(0);
    ClassAtom = RegisterClassW(&Class);
    Error = GetLastError();
    trace("style class registration: atom %#x error %lu\n", ClassAtom, Error);
    ok(ClassAtom != 0, "RegisterClassW failed, atom %#x error %lu\n", ClassAtom, Error);
    if (!ClassAtom)
        return;

    SetLastError(0);
    NoRedirection = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, ClassName, L"no redirection",
                                    WS_POPUP, 0, 0, 100, 100, NULL, NULL, Class.hInstance, NULL);
    Error = GetLastError();
    NoRedirectionStyle = NoRedirection ? (DWORD)GetWindowLongW(NoRedirection, GWL_EXSTYLE) : 0;
    trace("no-redirection create: hwnd %p error %lu exstyle %#lx\n", NoRedirection, Error, NoRedirectionStyle);
    ok(NoRedirection != NULL, "no-redirection CreateWindowExW returned %p error %lu\n", NoRedirection, Error);
    ok((NoRedirectionStyle & WS_EX_NOREDIRECTIONBITMAP) != 0,
       "no-redirection creation style is %#lx\n", NoRedirectionStyle);

    if (NoRedirection)
    {
        NoRedirectionStyle = (DWORD)GetWindowLongW(NoRedirection, GWL_EXSTYLE);
        SetLastError(0);
        PreviousStyle = (DWORD)SetWindowLongW(NoRedirection, GWL_EXSTYLE,
                                              (LONG)(NoRedirectionStyle & ~WS_EX_NOREDIRECTIONBITMAP));
        Error = GetLastError();
        ResultStyle = (DWORD)GetWindowLongW(NoRedirection, GWL_EXSTYLE);
        trace("no-redirection clear: previous %#lx error %lu resulting %#lx\n", PreviousStyle, Error, ResultStyle);
        ok(PreviousStyle == 0 && Error == ERROR_INVALID_PARAMETER,
           "clearing no-redirection returned %#lx, error %lu\n", PreviousStyle, Error);
        ok((ResultStyle & WS_EX_NOREDIRECTIONBITMAP) != 0,
           "cleared no-redirection style is %#lx (SetWindowLongW returned %#lx, error %lu)\n",
           ResultStyle, PreviousStyle, Error);

        NoRedirectionStyle = ResultStyle;
        SetLastError(0);
        PreviousStyle = (DWORD)SetWindowLongW(NoRedirection, GWL_EXSTYLE,
                                              (LONG)(NoRedirectionStyle | WS_EX_TOOLWINDOW));
        Error = GetLastError();
        ResultStyle = (DWORD)GetWindowLongW(NoRedirection, GWL_EXSTYLE);
        trace("no-redirection keep + toolwindow: previous %#lx error %lu resulting %#lx\n",
              PreviousStyle, Error, ResultStyle);
        ok(PreviousStyle == NoRedirectionStyle,
           "keeping no-redirection returned %#lx, error %lu\n", PreviousStyle, Error);
        ok((ResultStyle & (WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW)) ==
               (WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW),
           "kept no-redirection style is %#lx\n", ResultStyle);

        NoRedirectionStyle = ResultStyle;
        SetLastError(0);
        PreviousStyle = (DWORD)SetWindowLongW(NoRedirection, GWL_EXSTYLE,
                                              (LONG)(NoRedirectionStyle & ~(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW)));
        Error = GetLastError();
        ResultStyle = (DWORD)GetWindowLongW(NoRedirection, GWL_EXSTYLE);
        trace("no-redirection clear + toolwindow clear: previous %#lx error %lu resulting %#lx\n",
              PreviousStyle, Error, ResultStyle);
        ok(PreviousStyle == 0 && Error == ERROR_INVALID_PARAMETER,
           "clearing no-redirection with another bit returned %#lx, error %lu\n", PreviousStyle, Error);
        ok(ResultStyle == NoRedirectionStyle,
           "style after a rejected combined change is %#lx, expected %#lx\n", ResultStyle, NoRedirectionStyle);
    }

    SetLastError(0);
    Normal = CreateWindowExW(0, ClassName, L"normal", WS_POPUP, 0, 0, 100, 100,
                             NULL, NULL, Class.hInstance, NULL);
    Error = GetLastError();
    NormalStyle = Normal ? (DWORD)GetWindowLongW(Normal, GWL_EXSTYLE) : 0;
    trace("normal create: hwnd %p error %lu exstyle %#lx\n", Normal, Error, NormalStyle);
    ok(Normal != NULL, "normal CreateWindowExW returned %p error %lu\n", Normal, Error);

    if (Normal)
    {
        NormalStyle = (DWORD)GetWindowLongW(Normal, GWL_EXSTYLE);
        SetLastError(0);
        PreviousStyle = (DWORD)SetWindowLongW(Normal, GWL_EXSTYLE,
                                              (LONG)(NormalStyle | WS_EX_NOREDIRECTIONBITMAP));
        Error = GetLastError();
        ResultStyle = (DWORD)GetWindowLongW(Normal, GWL_EXSTYLE);
        trace("normal add: previous %#lx error %lu resulting %#lx\n", PreviousStyle, Error, ResultStyle);
        ok(PreviousStyle == 0 && Error == ERROR_INVALID_PARAMETER,
           "adding no-redirection returned %#lx, error %lu\n", PreviousStyle, Error);
        ok((ResultStyle & WS_EX_NOREDIRECTIONBITMAP) == 0,
           "added no-redirection style is %#lx (SetWindowLongW returned %#lx, error %lu)\n",
           ResultStyle, PreviousStyle, Error);

        SetLastError(0);
        PreviousStyle = (DWORD)SetWindowLongPtrW(Normal, GWL_EXSTYLE,
                                                 (LONG_PTR)(NormalStyle | WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW));
        Error = GetLastError();
        ResultStyle = (DWORD)GetWindowLongW(Normal, GWL_EXSTYLE);
        trace("normal add + toolwindow (ptr): previous %#lx error %lu resulting %#lx\n",
              PreviousStyle, Error, ResultStyle);
        ok(PreviousStyle == 0 && Error == ERROR_INVALID_PARAMETER,
           "adding no-redirection with another bit returned %#lx, error %lu\n", PreviousStyle, Error);
        ok(ResultStyle == NormalStyle,
           "style after a rejected combined change is %#lx, expected %#lx\n", ResultStyle, NormalStyle);
    }

    SetLastError(0);
    Layered = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED, ClassName, L"layered",
                              WS_POPUP, 0, 0, 100, 100, NULL, NULL, Class.hInstance, NULL);
    Error = GetLastError();
    LayeredStyle = Layered ? (DWORD)GetWindowLongW(Layered, GWL_EXSTYLE) : 0;
    trace("layered create: hwnd %p error %lu exstyle %#lx\n", Layered, Error, LayeredStyle);
    ok(Layered != NULL, "layered CreateWindowExW returned %p error %lu\n", Layered, Error);
    ok((LayeredStyle & WS_EX_NOREDIRECTIONBITMAP) != 0 && (LayeredStyle & WS_EX_LAYERED) != 0,
       "layered creation style is %#lx\n", LayeredStyle);

    if (Layered)
    {
        SetLastError(0);
        Success = SetLayeredWindowAttributes(Layered, 0, 128, LWA_ALPHA);
        Error = GetLastError();
        trace("layered attributes: result %d error %lu\n", Success, Error);
        ok(Success, "SetLayeredWindowAttributes returned %d error %lu\n", Success, Error);
    }

    if (NoRedirection)
    {
        SetLastError(0);
        WindowDc = GetDC(NoRedirection);
        Error = GetLastError();
        trace("no-redirection GetDC: dc %p error %lu\n", WindowDc, Error);
        ok(WindowDc != NULL, "GetDC returned %p error %lu\n", WindowDc, Error);
        if (WindowDc)
        {
            Released = ReleaseDC(NoRedirection, WindowDc);
            trace("no-redirection ReleaseDC: result %d\n", Released);
        }
    }

    if (Layered)
        DestroyWindow(Layered);
    if (Normal)
        DestroyWindow(Normal);
    if (NoRedirection)
        DestroyWindow(NoRedirection);
    UnregisterClassW(ClassName, Class.hInstance);
}

typedef HRESULT (WINAPI *PDWMFLUSH)(void);
typedef HRESULT (WINAPI *PDWMSETWINDOWATTRIBUTE)(HWND, DWORD, LPCVOID, DWORD);

static void
ShowCaptionWindow(
    _In_ HWND Window,
    _In_opt_ PDWMSETWINDOWATTRIBUTE SetAttribute)
{
    const BOOL DisableTransitions = TRUE;

    if (SetAttribute)
        SetAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &DisableTransitions, sizeof(DisableTransitions));
    ShowWindow(Window, SW_SHOWNOACTIVATE);
}

static void
CheckCaptionPixels(
    _In_ HWND Window,
    _In_ UINT Case,
    _In_ BOOL HasCaption,
    _In_ BOOL TransparentClient,
    _In_opt_ PDWMFLUSH Flush)
{
    RECT WindowRect;
    POINT Client = {0};
    COLORREF FramePixel, ClientPixel;
    BOOL HasGeometry;
    HRESULT hr;
    MSG Message;

    HasGeometry = GetWindowRect(Window, &WindowRect) && ClientToScreen(Window, &Client);
    ok(HasGeometry, "case %u: querying window geometry failed, error %lu\n", Case, GetLastError());
    if (!HasGeometry)
        return;

    ok((Client.y > WindowRect.top) == HasCaption,
       "case %u: client begins %ld pixels below the top of the window\n",
       Case, Client.y - WindowRect.top);

    if (!Flush)
    {
        skip("DwmFlush is unavailable, skipping caption and client pixels\n");
        return;
    }
    UpdateWindow(Window);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
    hr = Flush();
    if (hr == DWM_E_COMPOSITIONDISABLED)
    {
        skip("Desktop composition is disabled, skipping caption and client pixels\n");
        return;
    }
    ok(hr == S_OK, "case %u: DwmFlush returned %#lx\n", Case, hr);
    if (hr != S_OK)
        return;

    FramePixel = ScreenPixel(Window, WindowRect.left + 210 - Client.x, WindowRect.top + 16 - Client.y);
    ClientPixel = ScreenPixel(Window, 193, 57);
    ok(FramePixel != CLR_INVALID && ColorNear(FramePixel, 0, 255, 0, 8) == !HasCaption,
       "case %u: caption pixel is %#lx\n", Case, FramePixel);
    ok(ClientPixel != CLR_INVALID && ColorNear(ClientPixel, 0, 255, 0, 8) == TransparentClient,
       "case %u: client pixel is %#lx\n", Case, ClientPixel);
}

static void
CheckCaptionWindows(
    _In_ HINSTANCE Instance,
    _In_ const WCHAR *BottomName,
    _In_ const WCHAR *TopName,
    _In_opt_ PDWMFLUSH Flush,
    _In_opt_ PDWMSETWINDOWATTRIBUTE SetAttribute)
{
    static const struct
    {
        DWORD ExStyle;
        DWORD Style;
        BOOL HasCaption;
        BOOL TransparentClient;
    } Cases[] =
    {
        { 0, WS_OVERLAPPEDWINDOW, TRUE, FALSE },
        { WS_EX_NOREDIRECTIONBITMAP, WS_OVERLAPPEDWINDOW, TRUE, TRUE },
        { WS_EX_NOREDIRECTIONBITMAP, WS_POPUP, FALSE, TRUE },
    };
    HWND Bottom, Top;
    UINT i;

    Bottom = CreateWindowExW(WS_EX_TOPMOST, BottomName, L"", WS_POPUP,
                             100, 100, 520, 300, NULL, NULL, Instance, NULL);
    ok(Bottom != NULL, "creating the background failed, error %lu\n", GetLastError());
    if (!Bottom)
        return;
    ShowCaptionWindow(Bottom, SetAttribute);
    UpdateWindow(Bottom);

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Top = CreateWindowExW(WS_EX_TOPMOST | Cases[i].ExStyle, TopName, L"Caption visibility probe",
                              Cases[i].Style, 140, 140, 420, 210,
                              NULL, NULL, Instance, NULL);
        ok(Top != NULL, "case %u: creating the window failed, error %lu\n", i, GetLastError());
        if (!Top)
            continue;
        ShowCaptionWindow(Top, SetAttribute);
        SetForegroundWindow(Top);
        CheckCaptionPixels(Top, i, Cases[i].HasCaption, Cases[i].TransparentClient, Flush);
        DestroyWindow(Top);
    }
    DestroyWindow(Bottom);
}

START_TEST(noredirection_caption)
{
    static const WCHAR BottomName[] = L"NoRedirCaptionBackground";
    static const WCHAR TopName[] = L"NoRedirCaptionForeground";
    WNDCLASSW Class = {0};
    HINSTANCE Instance = GetModuleHandleW(NULL);
    HBRUSH Green = CreateSolidBrush(RGB(0, 255, 0));
    HMODULE DwmApi;
    PDWMFLUSH Flush = NULL;
    PDWMSETWINDOWATTRIBUTE SetAttribute = NULL;
    ATOM BottomAtom, TopAtom;

    ok(Green != NULL, "creating the background brush failed, error %lu\n", GetLastError());
    if (!Green)
        return;

    UsePhysicalPixels();
    Class.hInstance = Instance;
    Class.lpfnWndProc = NoRedirectionDefProc;
    Class.hbrBackground = Green;
    Class.lpszClassName = BottomName;
    BottomAtom = RegisterClassW(&Class);
    Class.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = TopName;
    TopAtom = RegisterClassW(&Class);
    ok(BottomAtom && TopAtom, "creating test classes failed, error %lu\n", GetLastError());

    if (BottomAtom && TopAtom)
    {
        DwmApi = LoadLibraryW(L"dwmapi.dll");
        if (DwmApi)
        {
            Flush = (PDWMFLUSH)GetProcAddress(DwmApi, "DwmFlush");
            SetAttribute = (PDWMSETWINDOWATTRIBUTE)GetProcAddress(DwmApi, "DwmSetWindowAttribute");
        }
        CheckCaptionWindows(Instance, BottomName, TopName, Flush, SetAttribute);
        if (DwmApi)
            FreeLibrary(DwmApi);
    }

    if (TopAtom)
        UnregisterClassW(TopName, Instance);
    if (BottomAtom)
        UnregisterClassW(BottomName, Instance);
    DeleteObject(Green);
}

START_TEST(noredirection_transparency)
{
    static const WCHAR BottomClassName[] = L"NoRedirBottom";
    static const WCHAR TopClassName[] = L"NoRedirTop";
    DWORD Pixels[CHAIN_WIDTH * CHAIN_HEIGHT] = {0};
    DXGI_SWAP_CHAIN_DESC1 Desc = {0};
    PDCOMPOSITIONCREATEDEVICE CreateComposition;
    PD3D11CREATEDEVICE CreateDevice;
    IDCompositionDevice *Composition = NULL;
    IDCompositionTarget *Target = NULL;
    IDCompositionVisual *Visual = NULL;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Texture2D *Buffer = NULL;
    IDXGISwapChain1 *SwapChain = NULL;
    IDXGIFactory2 *Factory = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIDevice *DxgiDevice = NULL;
    ID3D11Device *Device = NULL;
    HBRUSH GreenBrush = NULL;
    HMODULE D3d11 = NULL, Dcomp = NULL;
    WNDCLASSW BottomClass = {0}, TopClass = {0};
    HWND Bottom = NULL, Top = NULL;
    COLORREF PixelA, PixelB, PixelC, Uncovered;
    ATOM BottomAtom, TopAtom;
    HINSTANCE Instance;
    HRESULT hr;
    UINT X, Y;

    for (Y = 0; Y < CHAIN_HEIGHT; Y++)
    {
        for (X = 0; X < BAND_WIDTH; X++)
        {
            Pixels[Y * CHAIN_WIDTH + BAND_B_X + X] = 0x80800000;
            Pixels[Y * CHAIN_WIDTH + BAND_C_X + X] = 0xffff0000;
        }
    }

    UsePhysicalPixels();
    Instance = GetModuleHandleW(NULL);
    GreenBrush = CreateSolidBrush(RGB(0, 255, 0));
    BottomClass.lpfnWndProc = NoRedirectionDefProc;
    BottomClass.hInstance = Instance;
    BottomClass.hbrBackground = GreenBrush;
    BottomClass.lpszClassName = BottomClassName;
    BottomAtom = RegisterClassW(&BottomClass);
    TopClass.lpfnWndProc = NoRedirectionTopProc;
    TopClass.hInstance = Instance;
    TopClass.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    TopClass.lpszClassName = TopClassName;
    TopAtom = RegisterClassW(&TopClass);
    ok(BottomAtom != 0, "bottom RegisterClassW failed, error %lu\n", GetLastError());
    ok(TopAtom != 0, "top RegisterClassW failed, error %lu\n", GetLastError());
    if (!BottomAtom || !TopAtom)
        goto Cleanup;

    Bottom = CreateWindowExW(WS_EX_TOPMOST, BottomClassName, L"bottom", WS_POPUP | WS_VISIBLE,
                             100, 100, 240, 120, NULL, NULL, Instance, NULL);
    ok(Bottom != NULL, "bottom CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Bottom)
        goto Cleanup;
    UpdateWindow(Bottom);
    Pump(200);

    Top = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP, TopClassName, L"top",
                          WS_POPUP | WS_VISIBLE, 100, 100, 240, 120, NULL, NULL, Instance, NULL);
    ok(Top != NULL, "top CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Top)
        goto Cleanup;
    SetWindowPos(Top, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    SetForegroundWindow(Top);
    UpdateWindow(Top);
    Pump(200);

    D3d11 = LoadLibraryW(L"d3d11.dll");
    Dcomp = LoadLibraryW(L"dcomp.dll");
    CreateDevice = D3d11 ? (PD3D11CREATEDEVICE)GetProcAddress(D3d11, "D3D11CreateDevice") : NULL;
    CreateComposition = Dcomp ? (PDCOMPOSITIONCREATEDEVICE)GetProcAddress(Dcomp, "DCompositionCreateDevice") : NULL;
    if (!CreateDevice || !CreateComposition)
    {
        skip("d3d11 or dcomp is unavailable\n");
        goto Cleanup;
    }

    hr = CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                      D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(hr))
    {
        skip("D3D11CreateDevice failed, hr %#lx\n", hr);
        goto Cleanup;
    }
    hr = ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&DxgiDevice);
    if (SUCCEEDED(hr))
        hr = IDXGIDevice_GetAdapter(DxgiDevice, &Adapter);
    if (SUCCEEDED(hr))
        hr = IDXGIAdapter_GetParent(Adapter, &IID_IDXGIFactory2, (void **)&Factory);
    ok(hr == S_OK, "IDXGIFactory2 lookup failed, hr %#lx\n", hr);

    if (SUCCEEDED(hr))
    {
        Desc.Width = CHAIN_WIDTH;
        Desc.Height = CHAIN_HEIGHT;
        Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        Desc.SampleDesc.Count = 1;
        Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        Desc.BufferCount = 2;
        Desc.Scaling = DXGI_SCALING_STRETCH;
        Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        Desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        hr = IDXGIFactory2_CreateSwapChainForComposition(Factory, (IUnknown *)Device, &Desc, NULL, &SwapChain);
        ok(hr == S_OK, "CreateSwapChainForComposition failed, hr %#lx\n", hr);
    }
    if (SUCCEEDED(hr))
        hr = IDXGISwapChain1_GetBuffer(SwapChain, 0, &IID_ID3D11Texture2D, (void **)&Buffer);
    ok(hr == S_OK, "swap chain buffer lookup failed, hr %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ID3D11DeviceContext_UpdateSubresource(Context, (ID3D11Resource *)Buffer, 0, NULL, Pixels,
                                              CHAIN_WIDTH * sizeof(DWORD), 0);
        hr = IDXGISwapChain1_Present(SwapChain, 0, 0);
        trace("initial present returned %#lx\n", hr);
        ok(hr == S_OK, "initial Present failed, hr %#lx\n", hr);
    }

    if (SUCCEEDED(hr))
        hr = CreateComposition(DxgiDevice, &IID_IDCompositionDevice, (void **)&Composition);
    if (SUCCEEDED(hr))
        hr = IDCompositionDevice_CreateTargetForHwnd(Composition, Top, TRUE, &Target);
    if (SUCCEEDED(hr))
        hr = IDCompositionDevice_CreateVisual(Composition, &Visual);
    if (SUCCEEDED(hr))
        hr = IDCompositionVisual_SetContent(Visual, (IUnknown *)SwapChain);
    if (SUCCEEDED(hr))
        hr = IDCompositionVisual_SetOffsetX(Visual, (float)VISUAL_X);
    if (SUCCEEDED(hr))
        hr = IDCompositionVisual_SetOffsetY(Visual, (float)VISUAL_Y);
    if (SUCCEEDED(hr))
        hr = IDCompositionTarget_SetRoot(Target, Visual);
    if (SUCCEEDED(hr))
        hr = IDCompositionDevice_Commit(Composition);
    ok(hr == S_OK, "composition setup failed, hr %#lx\n", hr);

    if (SUCCEEDED(hr))
    {
        ID3D11DeviceContext_UpdateSubresource(Context, (ID3D11Resource *)Buffer, 0, NULL, Pixels,
                                              CHAIN_WIDTH * sizeof(DWORD), 0);
        hr = IDXGISwapChain1_Present(SwapChain, 0, 0);
        trace("composition present returned %#lx\n", hr);
    }
    if (SUCCEEDED(hr))
        hr = IDCompositionDevice_WaitForCommitCompletion(Composition);
    ok(hr == S_OK, "composition completion failed, hr %#lx\n", hr);

    if (SUCCEEDED(hr))
    {
        Pump(500);
        PixelA = ScreenPixel(Top, VISUAL_X + 24, VISUAL_Y + 24);
        PixelB = ScreenPixel(Top, VISUAL_X + 80, VISUAL_Y + 24);
        PixelC = ScreenPixel(Top, VISUAL_X + 136, VISUAL_Y + 24);
        Uncovered = ScreenPixel(Top, 200, 90);
        ok(ColorNear(PixelA, 0, 255, 0, 8),
           "transparent band pixel is %#lx (r %u g %u b %u)\n",
           PixelA, GetRValue(PixelA), GetGValue(PixelA), GetBValue(PixelA));
        ok(ColorNear(PixelB, 128, 128, 0, 8),
           "half-red band pixel is %#lx (r %u g %u b %u)\n",
           PixelB, GetRValue(PixelB), GetGValue(PixelB), GetBValue(PixelB));
        ok(ColorNear(PixelC, 255, 0, 0, 8),
           "opaque red band pixel is %#lx (r %u g %u b %u)\n",
           PixelC, GetRValue(PixelC), GetGValue(PixelC), GetBValue(PixelC));
        ok(ColorNear(Uncovered, 0, 255, 0, 8),
           "uncovered pixel is %#lx (r %u g %u b %u)\n",
           Uncovered, GetRValue(Uncovered), GetGValue(Uncovered), GetBValue(Uncovered));
    }

Cleanup:
    if (Visual)
        IDCompositionVisual_Release(Visual);
    if (Target)
        IDCompositionTarget_Release(Target);
    if (Composition)
        IDCompositionDevice_Release(Composition);
    if (Buffer)
        ID3D11Texture2D_Release(Buffer);
    if (SwapChain)
        IDXGISwapChain1_Release(SwapChain);
    if (Factory)
        IDXGIFactory2_Release(Factory);
    if (Adapter)
        IDXGIAdapter_Release(Adapter);
    if (DxgiDevice)
        IDXGIDevice_Release(DxgiDevice);
    if (Context)
        ID3D11DeviceContext_Release(Context);
    if (Device)
        ID3D11Device_Release(Device);
    if (Top)
        DestroyWindow(Top);
    if (Bottom)
        DestroyWindow(Bottom);
    if (TopAtom)
        UnregisterClassW(TopClassName, Instance);
    if (BottomAtom)
        UnregisterClassW(BottomClassName, Instance);
    if (GreenBrush)
        DeleteObject(GreenBrush);
    if (Dcomp)
        FreeLibrary(Dcomp);
    if (D3d11)
        FreeLibrary(D3d11);
}

typedef HRESULT (WINAPI *PFN_DWM_IS_COMP_ENABLED)(BOOL *);
typedef HRESULT (WINAPI *PFN_DWM_SET_WIN_ATTR)(HWND, DWORD, LPCVOID, DWORD);
typedef HRESULT (WINAPI *PFN_DWM_EXTEND_FRAME)(HWND, const void *);
typedef LONG (WINAPI *PFN_REG_CREATE_KEY_EX_W)(HKEY, LPCWSTR, DWORD, LPWSTR, DWORD, REGSAM,
                                               LPSECURITY_ATTRIBUTES, PHKEY, LPDWORD);
typedef LONG (WINAPI *PFN_REG_QUERY_VALUE_EX_W)(HKEY, LPCWSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
typedef LONG (WINAPI *PFN_REG_SET_VALUE_EX_W)(HKEY, LPCWSTR, DWORD, DWORD, const BYTE *, DWORD);
typedef LONG (WINAPI *PFN_REG_DELETE_VALUE_W)(HKEY, LPCWSTR);
typedef LONG (WINAPI *PFN_REG_CLOSE_KEY)(HKEY);

typedef struct _TEST_DWM_MARGINS
{
    int cxLeftWidth;
    int cxRightWidth;
    int cyTopHeight;
    int cyBottomHeight;
} TEST_DWM_MARGINS;

static COLORREF
AbsoluteScreenPixel(
    _In_ int ScreenX,
    _In_ int ScreenY)
{
    HDC Screen = GetDC(NULL);
    COLORREF Color = GetPixel(Screen, ScreenX, ScreenY);

    ReleaseDC(NULL, Screen);
    return Color;
}

static LRESULT CALLBACK
SplitPatternProc(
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
        RECT Rect, LeftHalf;
        HDC Dc = BeginPaint(Window, &Paint);

        GetClientRect(Window, &Rect);
        FillRect(Dc, &Rect, (HBRUSH)GetStockObject(WHITE_BRUSH));
        LeftHalf = Rect;
        LeftHalf.right = (Rect.left + Rect.right) / 2;
        FillRect(Dc, &LeftHalf, (HBRUSH)GetStockObject(BLACK_BRUSH));
        EndPaint(Window, &Paint);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static LRESULT CALLBACK
TransparentGlassProc(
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
        RECT Rect;
        HDC Dc = BeginPaint(Window, &Paint);

        GetClientRect(Window, &Rect);
        FillRect(Dc, &Rect, (HBRUSH)GetStockObject(BLACK_BRUSH));
        EndPaint(Window, &Paint);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static LRESULT CALLBACK
StdExtendFrameProc(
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
        RECT Rect, LeftStrip, RightPanel;
        BITMAPINFO Bmi = {{sizeof(BITMAPINFOHEADER), 40, -32, 1, 32, BI_RGB}};
        PULONG Bits = NULL;
        HBITMAP Dib;
        HDC Dc = BeginPaint(Window, &Paint);

        GetClientRect(Window, &Rect);
        LeftStrip = Rect;
        LeftStrip.right = min(Rect.right, 64);
        FillRect(Dc, &LeftStrip, (HBRUSH)GetStockObject(BLACK_BRUSH));

        RightPanel = Rect;
        RightPanel.left = LeftStrip.right;
        if (RightPanel.right > RightPanel.left)
        {
            HBRUSH Brush = CreateSolidBrush(RGB(200, 200, 200));
            FillRect(Dc, &RightPanel, Brush);
            DeleteObject(Brush);
        }

        Dib = CreateDIBSection(NULL, &Bmi, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
        if (Dib != NULL && Bits != NULL)
        {
            HDC MemDc = CreateCompatibleDC(Dc);
            UINT i;

            for (i = 0; i < 40u * 32u; ++i)
                Bits[i] = 0xFF0161B6u;
            if (MemDc != NULL)
            {
                HGDIOBJ Old = SelectObject(MemDc, Dib);
                BitBlt(Dc, 8, 12, 40, 32, MemDc, 0, 0, SRCCOPY);
                SelectObject(MemDc, Old);
                DeleteDC(MemDc);
            }
            DeleteObject(Dib);
        }
        EndPaint(Window, &Paint);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

START_TEST(noredirection_chrome_and_backdrop)
{
    static const WCHAR GreenClassName[] = L"DCompChromeGreenBgClass";
    static const WCHAR FramedClassName[] = L"DCompNoRedirFramedClass";
    static const WCHAR PatternClassName[] = L"DCompBackdropPatternClass";
    static const WCHAR GlassClassName[] = L"DCompBackdropGlassClass";
    static const WCHAR StdExtendClassName[] = L"DCompStdExtendFrameClass";
    HINSTANCE Instance = GetModuleHandleW(NULL);
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    HMODULE AdvApi = LoadLibraryW(L"advapi32.dll");
    PFN_DWM_IS_COMP_ENABLED IsCompEnabled = NULL;
    PFN_DWM_SET_WIN_ATTR SetWinAttr = NULL;
    PFN_DWM_EXTEND_FRAME ExtendFrame = NULL;
    BOOL Composed = FALSE;
    HBRUSH GreenBrush = NULL;
    WNDCLASSW Wc;
    ATOM GreenAtom = 0, FramedAtom = 0, PatternAtom = 0, GlassAtom = 0, StdExtendAtom = 0;
    HWND GreenBg = NULL, Framed = NULL, Pattern = NULL, Glass = NULL, StdExtend = NULL;

    if (DwmApi != NULL)
    {
        IsCompEnabled = (PFN_DWM_IS_COMP_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled");
        SetWinAttr = (PFN_DWM_SET_WIN_ATTR)GetProcAddress(DwmApi, "DwmSetWindowAttribute");
        ExtendFrame = (PFN_DWM_EXTEND_FRAME)GetProcAddress(DwmApi, "DwmExtendFrameIntoClientArea");
    }
    if (!IsCompEnabled || !SetWinAttr || !ExtendFrame || FAILED(IsCompEnabled(&Composed)) || !Composed)
    {
        skip("Desktop composition is not active\n");
        goto Cleanup;
    }

    GreenBrush = CreateSolidBrush(RGB(0, 255, 0));
    ZeroMemory(&Wc, sizeof(Wc));
    Wc.lpfnWndProc = NoRedirectionDefProc;
    Wc.hInstance = Instance;
    Wc.hbrBackground = GreenBrush;
    Wc.lpszClassName = GreenClassName;
    GreenAtom = RegisterClassW(&Wc);

    ZeroMemory(&Wc, sizeof(Wc));
    Wc.lpfnWndProc = NoRedirectionTopProc;
    Wc.hInstance = Instance;
    Wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    Wc.lpszClassName = FramedClassName;
    FramedAtom = RegisterClassW(&Wc);

    ZeroMemory(&Wc, sizeof(Wc));
    Wc.lpfnWndProc = SplitPatternProc;
    Wc.hInstance = Instance;
    Wc.lpszClassName = PatternClassName;
    PatternAtom = RegisterClassW(&Wc);

    ZeroMemory(&Wc, sizeof(Wc));
    Wc.lpfnWndProc = TransparentGlassProc;
    Wc.hInstance = Instance;
    Wc.lpszClassName = GlassClassName;
    GlassAtom = RegisterClassW(&Wc);

    ZeroMemory(&Wc, sizeof(Wc));
    Wc.lpfnWndProc = StdExtendFrameProc;
    Wc.hInstance = Instance;
    Wc.lpszClassName = StdExtendClassName;
    StdExtendAtom = RegisterClassW(&Wc);

    ok(GreenAtom && FramedAtom && PatternAtom && GlassAtom && StdExtendAtom,
       "RegisterClassW failed: %lu\n", GetLastError());
    if (!GreenAtom || !FramedAtom || !PatternAtom || !GlassAtom || !StdExtendAtom)
        goto Cleanup;

    GreenBg = CreateWindowExW(WS_EX_TOPMOST, GreenClassName, L"green-bg",
                              WS_POPUP | WS_VISIBLE, 120, 120, 320, 220,
                              NULL, NULL, Instance, NULL);
    Framed = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP,
                             FramedClassName, L"NoRedir Chrome Test",
                             WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             150, 145, 260, 160,
                             NULL, NULL, Instance, NULL);
    ok(GreenBg != NULL && Framed != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (GreenBg != NULL && Framed != NULL)
    {
        RECT WinRect = {0};
        POINT ClientOrigin = {0, 0};
        COLORREF CapPixel, ClientPixel;
        COLORREF CustomCap = RGB(20, 60, 180);
        COLORREF CustomBorder = RGB(220, 40, 30);
        DWORD NoRound = 1; /* DWMWCP_DONOTROUND */
        HRESULT Hr;

        SetWindowPos(Framed, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        SetForegroundWindow(Framed);
        Pump(350);

        GetWindowRect(Framed, &WinRect);
        ClientToScreen(Framed, &ClientOrigin);
        ok(ClientOrigin.y > WinRect.top + 12,
           "expected non-empty caption height (%ld..%ld)\n", WinRect.top, ClientOrigin.y);

        CapPixel = AbsoluteScreenPixel(WinRect.left + 120,
                                       (WinRect.top + ClientOrigin.y) / 2);
        ClientPixel = ScreenPixel(Framed, 60, 40);
        ok(!ColorNear(CapPixel, 0, 255, 0, 16),
           "WS_EX_NOREDIRECTIONBITMAP caption was not rendered (pixel %#lx)\n", CapPixel);
        ok(ColorNear(ClientPixel, 0, 255, 0, 8),
           "uncovered NoRedirection client interior is %#lx, expected green\n", ClientPixel);

        Hr = SetWinAttr(Framed, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &NoRound, sizeof(NoRound));
        ok(Hr == S_OK, "DWMWA_WINDOW_CORNER_PREFERENCE failed: %#lx\n", Hr);
        Hr = SetWinAttr(Framed, 35 /* DWMWA_CAPTION_COLOR */, &CustomCap, sizeof(CustomCap));
        ok(Hr == S_OK, "DWMWA_CAPTION_COLOR failed: %#lx\n", Hr);
        Hr = SetWinAttr(Framed, 34 /* DWMWA_BORDER_COLOR */, &CustomBorder, sizeof(CustomBorder));
        ok(Hr == S_OK, "DWMWA_BORDER_COLOR failed: %#lx\n", Hr);
        Pump(350);

        CapPixel = AbsoluteScreenPixel(WinRect.left + 135, WinRect.top + 4);
        ClientPixel = ScreenPixel(Framed, 60, 40);
        ok(ColorNear(CapPixel, 20, 60, 180, 16),
           "custom caption pixel is %#lx (r %u g %u b %u)\n",
           CapPixel, GetRValue(CapPixel), GetGValue(CapPixel), GetBValue(CapPixel));
        ok(ColorNear(ClientPixel, 0, 255, 0, 8),
           "client interior after custom caption color is %#lx\n", ClientPixel);

        {
            DWORD DefaultColor = 0xFFFFFFFFu;
            DWORD BackdropNone = 1; /* DWMSBT_NONE */
            DWORD BackdropMain = 2; /* DWMSBT_MAINWINDOW */
            DWORD Round = 2; /* DWMWCP_ROUND */
            TEST_DWM_MARGINS SheetMargins = {-1, -1, -1, -1};
            COLORREF SheetCap = RGB(180, 40, 20);
            COLORREF CornerPixel;

            Hr = SetWinAttr(Framed, 35 /* DWMWA_CAPTION_COLOR */, &DefaultColor, sizeof(DefaultColor));
            ok(Hr == S_OK, "DWMWA_CAPTION_COLOR default failed: %#lx\n", Hr);
            Hr = SetWinAttr(Framed, 34 /* DWMWA_BORDER_COLOR */, &DefaultColor, sizeof(DefaultColor));
            ok(Hr == S_OK, "DWMWA_BORDER_COLOR default failed: %#lx\n", Hr);
            Hr = SetWinAttr(Framed, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &Round, sizeof(Round));
            ok(Hr == S_OK, "DWMWA_WINDOW_CORNER_PREFERENCE round failed: %#lx\n", Hr);
            Hr = SetWinAttr(Framed, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */, &BackdropNone, sizeof(BackdropNone));
            ok(Hr == S_OK, "DWMWA_SYSTEMBACKDROP_TYPE none failed: %#lx\n", Hr);
            Pump(350);

            CapPixel = AbsoluteScreenPixel(WinRect.left + 135, (WinRect.top + ClientOrigin.y) / 2);
            CornerPixel = AbsoluteScreenPixel(WinRect.left, WinRect.top);
            ok(!ColorNear(CapPixel, 0, 255, 0, 16),
               "DWMSBT_NONE NoRedirection caption became transparent (%#lx)\n", CapPixel);
            ok(ColorNear(CornerPixel, 0, 255, 0, 16),
               "DWMSBT_NONE NoRedirection outer corner was not rounded (%#lx)\n", CornerPixel);

            Hr = SetWinAttr(Framed, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &NoRound, sizeof(NoRound));
            ok(Hr == S_OK, "DWMWA_WINDOW_CORNER_PREFERENCE donotround failed: %#lx\n", Hr);
            Hr = SetWinAttr(Framed, 35 /* DWMWA_CAPTION_COLOR */, &CustomCap, sizeof(CustomCap));
            ok(Hr == S_OK, "DWMWA_CAPTION_COLOR with DWMSBT_NONE failed: %#lx\n", Hr);
            Pump(350);

            CapPixel = AbsoluteScreenPixel(WinRect.left + 135, WinRect.top + 4);
            ClientPixel = ScreenPixel(Framed, 60, 40);
            ok(ColorNear(CapPixel, 20, 60, 180, 16),
               "DWMSBT_NONE custom caption pixel is %#lx (r %u g %u b %u)\n",
               CapPixel, GetRValue(CapPixel), GetGValue(CapPixel), GetBValue(CapPixel));
            ok(ColorNear(ClientPixel, 0, 255, 0, 8),
               "client interior after DWMSBT_NONE custom caption is %#lx\n", ClientPixel);

            ExtendFrame(Framed, &SheetMargins);
            Hr = SetWinAttr(Framed, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */, &BackdropMain, sizeof(BackdropMain));
            ok(Hr == S_OK, "DWMWA_SYSTEMBACKDROP_TYPE main failed: %#lx\n", Hr);
            Hr = SetWinAttr(Framed, 35 /* DWMWA_CAPTION_COLOR */, &SheetCap, sizeof(SheetCap));
            ok(Hr == S_OK, "DWMWA_CAPTION_COLOR on SheetOfGlass failed: %#lx\n", Hr);
            Pump(350);

            CapPixel = AbsoluteScreenPixel(WinRect.left + 135, WinRect.top + 4);
            ok(ColorNear(CapPixel, 180, 40, 20, 16),
               "SheetOfGlass custom caption pixel is %#lx (r %u g %u b %u)\n",
               CapPixel, GetRValue(CapPixel), GetGValue(CapPixel), GetBValue(CapPixel));
        }
    }

    if (Framed)
    {
        DestroyWindow(Framed);
        Framed = NULL;
    }
    if (GreenBg)
    {
        DestroyWindow(GreenBg);
        GreenBg = NULL;
    }

    /* LiberNT policy check when ReactOS.Dwm.Settings message window is present. */
    {
        HWND SettingsWnd = FindWindowExW(HWND_MESSAGE, NULL, L"ReactOS.Dwm.Settings", NULL);
        PFN_REG_CREATE_KEY_EX_W pRegCreateKeyExW = AdvApi ?
            (PFN_REG_CREATE_KEY_EX_W)GetProcAddress(AdvApi, "RegCreateKeyExW") : NULL;
        PFN_REG_QUERY_VALUE_EX_W pRegQueryValueExW = AdvApi ?
            (PFN_REG_QUERY_VALUE_EX_W)GetProcAddress(AdvApi, "RegQueryValueExW") : NULL;
        PFN_REG_SET_VALUE_EX_W pRegSetValueExW = AdvApi ?
            (PFN_REG_SET_VALUE_EX_W)GetProcAddress(AdvApi, "RegSetValueExW") : NULL;
        PFN_REG_DELETE_VALUE_W pRegDeleteValueW = AdvApi ?
            (PFN_REG_DELETE_VALUE_W)GetProcAddress(AdvApi, "RegDeleteValueW") : NULL;
        PFN_REG_CLOSE_KEY pRegCloseKey = AdvApi ?
            (PFN_REG_CLOSE_KEY)GetProcAddress(AdvApi, "RegCloseKey") : NULL;

        if (SettingsWnd != NULL && pRegCreateKeyExW && pRegQueryValueExW &&
            pRegSetValueExW && pRegDeleteValueW && pRegCloseKey)
        {
            HKEY Key = NULL;
            DWORD OrigVal = 0, OrigType = 0, OrigSize = sizeof(OrigVal);
            BOOL HadOrig = FALSE;
            DWORD Zero = 0, One = 1;
            DWORD Transient = 3; /* DWMSBT_TRANSIENTWINDOW */
            TEST_DWM_MARGINS Margins = {-1, -1, -1, -1};
            ULONG_PTR Reply = 0;

            if (pRegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\ReactOS\\DWM", 0, NULL, 0,
                                 KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &Key, NULL) == ERROR_SUCCESS)
            {
                HadOrig = (pRegQueryValueExW(Key, L"ForceSoftwareBlur", NULL, &OrigType,
                                             (BYTE *)&OrigVal, &OrigSize) == ERROR_SUCCESS &&
                           OrigType == REG_DWORD);
                pRegSetValueExW(Key, L"ForceSoftwareBlur", 0, REG_DWORD,
                                (const BYTE *)&Zero, sizeof(Zero));
                SendMessageTimeoutW(SettingsWnd, WM_SETTINGCHANGE, 0, 0,
                                    SMTO_ABORTIFHUNG, 500, &Reply);

                Pattern = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, PatternClassName,
                                          L"backdrop-pattern", WS_POPUP | WS_VISIBLE,
                                          120, 120, 320, 180, NULL, NULL, Instance, NULL);
                Glass = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, GlassClassName,
                                        L"backdrop-glass", WS_POPUP | WS_OVERLAPPED,
                                        200, 150, 160, 120, Pattern, NULL, Instance, NULL);
                if (Pattern != NULL && Glass != NULL)
                {
                    COLORREF P0, P1, P2, P3;

                    ExtendFrame(Glass, &Margins);
                    SetWinAttr(Glass, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */,
                               &Transient, sizeof(Transient));
                    SetPropW(Glass, L"ReactOS.Dwm.BackdropOpacity", (HANDLE)(ULONG_PTR)1);
                    SetPropW(Glass, L"ReactOS.Dwm.BackdropColor",
                             (HANDLE)(ULONG_PTR)(RGB(48, 64, 96) + 1));
                    ShowWindow(Glass, SW_SHOW);
                    SetForegroundWindow(Glass);
                    RedrawWindow(Pattern, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
                    RedrawWindow(Glass, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
                    Pump(400);

                    P1 = AbsoluteScreenPixel(280 - 3, 210);
                    P2 = AbsoluteScreenPixel(280 + 3, 210);
                    ok(!(ColorNear(P1, 0, 0, 0, 8) && ColorNear(P2, 255, 255, 255, 8)),
                       "Acrylic window left an uncomposited transparent hole (%#lx vs %#lx)\n",
                       P1, P2);

                    pRegSetValueExW(Key, L"ForceSoftwareBlur", 0, REG_DWORD,
                                    (const BYTE *)&One, sizeof(One));
                    SendMessageTimeoutW(SettingsWnd, WM_SETTINGCHANGE, 0, 0,
                                        SMTO_ABORTIFHUNG, 500, &Reply);
                    RedrawWindow(Pattern, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
                    RedrawWindow(Glass, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
                    Pump(500);

                    P0 = AbsoluteScreenPixel(280 - 45, 210);
                    P1 = AbsoluteScreenPixel(280 - 3, 210);
                    P2 = AbsoluteScreenPixel(280 + 3, 210);
                    P3 = AbsoluteScreenPixel(280 + 45, 210);
                    ok(GetRValue(P0) < GetRValue(P1) &&
                       GetRValue(P1) < GetRValue(P2) &&
                       GetRValue(P2) < GetRValue(P3),
                       "ForceSoftwareBlur=1 did not produce Gaussian gradient (%u, %u, %u, %u)\n",
                       GetRValue(P0), GetRValue(P1), GetRValue(P2), GetRValue(P3));
                }

                if (HadOrig)
                {
                    pRegSetValueExW(Key, L"ForceSoftwareBlur", 0, REG_DWORD,
                                    (const BYTE *)&OrigVal, sizeof(OrigVal));
                }
                else
                {
                    pRegDeleteValueW(Key, L"ForceSoftwareBlur");
                }
                SendMessageTimeoutW(SettingsWnd, WM_SETTINGCHANGE, 0, 0,
                                    SMTO_ABORTIFHUNG, 500, &Reply);

                StdExtend = CreateWindowExW(WS_EX_TOPMOST, StdExtendClassName, L" ",
                                            WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                            160, 140, 260, 160, NULL, NULL, Instance, NULL);
                ok(StdExtend != NULL, "StdExtend CreateWindowExW failed: %lu\n", GetLastError());
                if (StdExtend != NULL)
                {
                    TEST_DWM_MARGINS ExtMargins = {64, 0, 8, 0};
                    RECT ExtRect = {0};
                    POINT ExtClient = {0, 0};
                    DWORD MainType = 2; /* DWMSBT_MAINWINDOW */
                    COLORREF CapPx, LogoPx, DarkRailPx;

                    pRegSetValueExW(Key, L"ForceSoftwareBlur", 0, REG_DWORD,
                                    (const BYTE *)&Zero, sizeof(Zero));
                    SendMessageTimeoutW(SettingsWnd, WM_SETTINGCHANGE, 0, 0,
                                        SMTO_ABORTIFHUNG, 500, &Reply);

                    ExtendFrame(StdExtend, &ExtMargins);
                    SetWinAttr(StdExtend, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */,
                               &MainType, sizeof(MainType));
                    SetPropW(StdExtend, L"ReactOS.Dwm.BackdropColor",
                             (HANDLE)(ULONG_PTR)(RGB(28, 32, 40) + 1));
                    SetPropW(StdExtend, L"ReactOS.Dwm.BackdropColorization",
                             (HANDLE)(ULONG_PTR)(RGB(39, 43, 51) + 1));
                    SetForegroundWindow(StdExtend);
                    RedrawWindow(StdExtend, NULL, NULL,
                                 RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
                    Pump(400);

                    GetWindowRect(StdExtend, &ExtRect);
                    ClientToScreen(StdExtend, &ExtClient);
                    CapPx = AbsoluteScreenPixel(ExtRect.left + 90,
                                                (ExtRect.top + ExtClient.y) / 2);
                    LogoPx = ScreenPixel(StdExtend, 24, 24);
                    DarkRailPx = ScreenPixel(StdExtend, 56, 24);
                    ok(!ColorNear(CapPx, 0, 0, 0, 8),
                       "standard caption with DwmExtendFrameIntoClientArea rendered pitch black (%#lx)\n",
                       CapPx);
                    ok(ColorNear(LogoPx, 1, 97, 182, 10),
                       "32bpp extended-frame watermark pixel is %#lx (r %u g %u b %u), expected (1, 97, 182)\n",
                       LogoPx, GetRValue(LogoPx), GetGValue(LogoPx), GetBValue(LogoPx));
                    ok((int)GetRValue(DarkRailPx) + GetGValue(DarkRailPx) + GetBValue(DarkRailPx) < 180,
                       "dark BackdropColor extended rail fell back to light %#lx (r %u g %u b %u)\n",
                       DarkRailPx, GetRValue(DarkRailPx), GetGValue(DarkRailPx), GetBValue(DarkRailPx));

                    DestroyWindow(StdExtend);
                    StdExtend = NULL;
                }

                if (HadOrig)
                {
                    pRegSetValueExW(Key, L"ForceSoftwareBlur", 0, REG_DWORD,
                                    (const BYTE *)&OrigVal, sizeof(OrigVal));
                }
                else
                {
                    pRegDeleteValueW(Key, L"ForceSoftwareBlur");
                }
                SendMessageTimeoutW(SettingsWnd, WM_SETTINGCHANGE, 0, 0,
                                    SMTO_ABORTIFHUNG, 500, &Reply);
                pRegCloseKey(Key);
            }
        }
    }

Cleanup:
    if (StdExtend)
        DestroyWindow(StdExtend);
    if (Glass)
        DestroyWindow(Glass);
    if (Pattern)
        DestroyWindow(Pattern);
    if (Framed)
        DestroyWindow(Framed);
    if (GreenBg)
        DestroyWindow(GreenBg);
    if (StdExtendAtom)
        UnregisterClassW(StdExtendClassName, Instance);
    if (GlassAtom)
        UnregisterClassW(GlassClassName, Instance);
    if (PatternAtom)
        UnregisterClassW(PatternClassName, Instance);
    if (FramedAtom)
        UnregisterClassW(FramedClassName, Instance);
    if (GreenAtom)
        UnregisterClassW(GreenClassName, Instance);
    if (GreenBrush)
        DeleteObject(GreenBrush);
    if (AdvApi)
        FreeLibrary(AdvApi);
    if (DwmApi)
        FreeLibrary(DwmApi);
}
