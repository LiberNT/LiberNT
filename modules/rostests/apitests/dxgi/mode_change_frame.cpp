/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that Direct3D and OpenGL windows keep their last frame when the display mode changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_4.h>
#include <dwmapi.h>
#include <GL/gl.h>

#define FRAME_COLOR RGB(0, 255, 0)
#define GDI_COLOR RGB(160, 0, 80)

static HRESULT (WINAPI *Flush)(void);
static PFN_D3D11_CREATE_DEVICE CreateDevice;
static ID3D11Device *Device;
static ID3D11DeviceContext *Context;
static IDXGIFactory2 *Factory;
static ULONG Paints;

static LRESULT CALLBACK FrameProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    PAINTSTRUCT Paint;

    switch (Message)
    {
        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT:
            BeginPaint(Window, &Paint);
            EndPaint(Window, &Paint);
            Paints++;
            return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void DispatchMessages(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static void CheckScreen(const char *Name, const char *When, HWND Window, COLORREF Expected)
{
    POINT Point = {30, 30};
    HDC Screen = GetDC(NULL);
    COLORREF Color;

    ok(Flush() == S_OK, "%s, %s: DwmFlush failed\n", Name, When);
    ok(Flush() == S_OK, "%s, %s: DwmFlush failed\n", Name, When);
    ClientToScreen(Window, &Point);
    Color = GetPixel(Screen, Point.x, Point.y);
    ok(Color == Expected, "%s, %s: the screen shows %06lx, expected %06lx\n", Name, When, Color, Expected);
    ReleaseDC(NULL, Screen);
}

static void CheckChange(const char *Name, const char *When, HWND Top, HWND Window, DEVMODEW *Mode)
{
    LONG Result;

    Paints = 0;
    Result = ChangeDisplaySettingsExW(NULL, Mode, NULL, Mode != NULL ? CDS_FULLSCREEN : 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%s, %s: returned %ld\n", Name, When, Result);
    CheckScreen(Name, When, Window, FRAME_COLOR);
    ok(!GetUpdateRect(Top, NULL, FALSE), "%s, %s: the window has to paint\n", Name, When);
    ok(!GetUpdateRect(Window, NULL, FALSE), "%s, %s: the window of the frame has to paint\n", Name, When);
    DispatchMessages();
    ok(Paints == 0, "%s, %s: %lu WM_PAINT\n", Name, When, Paints);
    CheckScreen(Name, When, Window, FRAME_COLOR);
}

static BOOL PresentFrame(const char *Name, IDXGISwapChain1 *Chain)
{
    static const FLOAT Green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    ID3D11Texture2D *Buffer = NULL;
    ID3D11RenderTargetView *View = NULL;
    HRESULT Result;

    Result = Chain->GetBuffer(0, IID_ID3D11Texture2D, (void **)&Buffer);
    ok(Result == S_OK, "%s: GetBuffer gives %08lx\n", Name, Result);
    if (Result != S_OK)
        return FALSE;
    Result = Device->CreateRenderTargetView(Buffer, NULL, &View);
    ok(Result == S_OK, "%s: CreateRenderTargetView gives %08lx\n", Name, Result);
    if (Result == S_OK)
    {
        Context->ClearRenderTargetView(View, Green);
        View->Release();
    }
    Buffer->Release();
    if (Result != S_OK)
        return FALSE;
    Result = Chain->Present(1, 0);
    ok(Result == S_OK, "%s: Present gives %08lx\n", Name, Result);
    return Result == S_OK;
}

static BOOL FillWindow(HWND Window)
{
    HBRUSH Brush = CreateSolidBrush(GDI_COLOR);
    HDC Dc = GetDC(Window);
    BOOL Filled = FALSE;
    RECT Client;

    if (Brush != NULL && Dc != NULL && GetClientRect(Window, &Client))
        Filled = FillRect(Dc, &Client, Brush);
    GdiFlush();
    if (Dc != NULL)
        ReleaseDC(Window, Dc);
    if (Brush != NULL)
        DeleteObject(Brush);
    return Filled;
}

static void TestFrame(const char *Name, DXGI_SWAP_EFFECT Effect, DWORD ExStyle, BOOL Child, DEVMODEW *Smaller)
{
    HINSTANCE Instance = GetModuleHandleW(NULL);
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    IDXGISwapChain1 *Chain = NULL;
    HWND Top, Window;
    HRESULT Result;
    RECT Client;

    Top = CreateWindowExW(ExStyle | WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"ModeChangeFrame", L"", WS_POPUP | WS_CLIPCHILDREN,
                          40, 40, 300, 200, NULL, NULL, Instance, NULL);
    ok(Top != NULL, "%s: CreateWindow failed, error %lu\n", Name, GetLastError());
    if (Top == NULL)
        return;
    Window = Top;
    if (Child)
        Window = CreateWindowExW(0, L"ModeChangeFrame", L"", WS_CHILD | WS_VISIBLE, 100, 60, 80, 60, Top, NULL, Instance, NULL);
    ok(Window != NULL, "%s: CreateWindow failed, error %lu\n", Name, GetLastError());
    if (Window == NULL)
    {
        DestroyWindow(Top);
        return;
    }
    ShowWindow(Top, SW_SHOWNOACTIVATE);
    UpdateWindow(Top);
    UpdateWindow(Window);
    DispatchMessages();
    if ((!(ExStyle & WS_EX_NOREDIRECTIONBITMAP) && !FillWindow(Top)) || !GetClientRect(Window, &Client))
    {
        ok(FALSE, "%s: the window has no GDI picture or no size\n", Name);
        DestroyWindow(Top);
        return;
    }

    Desc.Width = Client.right;
    Desc.Height = Client.bottom;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = Effect == DXGI_SWAP_EFFECT_DISCARD ? 1 : 2;
    Desc.SwapEffect = Effect;
    Result = Factory->CreateSwapChainForHwnd(Device, Window, &Desc, NULL, NULL, &Chain);
    ok(Result == S_OK, "%s: CreateSwapChainForHwnd gives %08lx\n", Name, Result);
    if (Result == S_OK)
    {
        if (PresentFrame(Name, Chain))
        {
            DispatchMessages();
            CheckScreen(Name, "first mode", Window, FRAME_COLOR);
            CheckChange(Name, "smaller mode", Top, Window, Smaller);
            CheckChange(Name, "first mode again", Top, Window, NULL);
        }
        Chain->Release();
        Context->ClearState();
        Context->Flush();
    }
    DestroyWindow(Top);
}

static BOOL SwapFrame(const char *Name, HDC Dc)
{
    BOOL Swapped = SwapBuffers(Dc);

    ok(Swapped, "%s: SwapBuffers failed, error %lu\n", Name, GetLastError());
    DispatchMessages();
    return Swapped;
}

static void TestOpenGl(DEVMODEW *Smaller)
{
    static const char Name[] = "OpenGL frame";
    PIXELFORMATDESCRIPTOR Format = {};
    HMODULE Module = LoadLibraryW(L"opengl32.dll");
    HGLRC (WINAPI *Create)(HDC) = (HGLRC (WINAPI *)(HDC))GetProcAddress(Module, "wglCreateContext");
    BOOL (WINAPI *Select)(HDC, HGLRC) = (BOOL (WINAPI *)(HDC, HGLRC))GetProcAddress(Module, "wglMakeCurrent");
    BOOL (WINAPI *Delete)(HGLRC) = (BOOL (WINAPI *)(HGLRC))GetProcAddress(Module, "wglDeleteContext");
    void (WINAPI *ClearColor)(GLclampf, GLclampf, GLclampf, GLclampf) =
        (void (WINAPI *)(GLclampf, GLclampf, GLclampf, GLclampf))GetProcAddress(Module, "glClearColor");
    void (WINAPI *Clear)(GLbitfield) = (void (WINAPI *)(GLbitfield))GetProcAddress(Module, "glClear");
    BOOL FormatSet, Current = FALSE;
    HGLRC Gl = NULL;
    HWND Window;
    HDC Dc;

    if (Create == NULL || Select == NULL || Delete == NULL || ClearColor == NULL || Clear == NULL)
    {
        ok(FALSE, "%s: a function of opengl32.dll is missing\n", Name);
        return;
    }
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"ModeChangeFrame", L"", WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                             40, 40, 300, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "%s: CreateWindow failed, error %lu\n", Name, GetLastError());
    if (Window == NULL)
        return;
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    DispatchMessages();
    Dc = GetDC(Window);
    if (Dc == NULL)
    {
        ok(FALSE, "%s: no DC\n", Name);
        DestroyWindow(Window);
        return;
    }
    Format.nSize = sizeof(Format);
    Format.nVersion = 1;
    Format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    Format.iPixelType = PFD_TYPE_RGBA;
    Format.cColorBits = 32;
    FormatSet = SetPixelFormat(Dc, ChoosePixelFormat(Dc, &Format), &Format);
    ok(FormatSet, "%s: SetPixelFormat failed, error %lu\n", Name, GetLastError());
    if (FormatSet)
    {
        Gl = Create(Dc);
        ok(Gl != NULL, "%s: no context, error %lu\n", Name, GetLastError());
    }
    if (Gl != NULL)
    {
        Current = Select(Dc, Gl);
        ok(Current, "%s: wglMakeCurrent failed, error %lu\n", Name, GetLastError());
    }
    if (Current)
    {
        ClearColor(1.0f, 0.0f, 0.0f, 1.0f);
        Clear(GL_COLOR_BUFFER_BIT);
        if (SwapFrame(Name, Dc))
            CheckScreen(Name, "frame before", Window, RGB(255, 0, 0));
        ClearColor(0.0f, 1.0f, 0.0f, 1.0f);
        Clear(GL_COLOR_BUFFER_BIT);
        if (SwapFrame(Name, Dc))
        {
            CheckScreen(Name, "first mode", Window, FRAME_COLOR);
            CheckChange(Name, "smaller mode", Window, Window, Smaller);
            CheckChange(Name, "first mode again", Window, Window, NULL);
        }
        Select(NULL, NULL);
    }
    if (Gl != NULL)
        Delete(Gl);
    ReleaseDC(Window, Dc);
    DestroyWindow(Window);
}

static void TestHeldDc(DEVMODEW *Smaller)
{
    static const char Name[] = "DC held by a hidden window";
    RECT Area = {0, 0, 300, 200};
    LONG Result;
    HBRUSH Brush;
    HWND Window;
    ULONG Round;
    HDC Dc;

    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"ModeChangeFrame", L"", WS_POPUP,
                             40, 40, 300, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "%s: CreateWindow failed, error %lu\n", Name, GetLastError());
    if (Window == NULL)
        return;
    Dc = GetDC(Window);
    Brush = CreateSolidBrush(FRAME_COLOR);
    if (Dc == NULL || Brush == NULL)
        ok(FALSE, "%s: no DC or no brush\n", Name);
    for (Round = 0; Dc != NULL && Brush != NULL && Round < 2; Round++)
    {
        ShowWindow(Window, SW_HIDE);
        Result = ChangeDisplaySettingsExW(NULL, Round ? NULL : Smaller, NULL, Round ? 0 : CDS_FULLSCREEN, NULL);
        ok(Result == DISP_CHANGE_SUCCESSFUL, "%s: returned %ld\n", Name, Result);
        ShowWindow(Window, SW_SHOWNOACTIVATE);
        UpdateWindow(Window);
        DispatchMessages();
        ok(FillRect(Dc, &Area, Brush), "%s: FillRect failed\n", Name);
        GdiFlush();
        CheckScreen(Name, Round ? "first mode again" : "smaller mode", Window, FRAME_COLOR);
        ok(GetPixel(Dc, 30, 30) == FRAME_COLOR, "%s: the window has %06lx\n", Name, GetPixel(Dc, 30, 30));
    }
    if (Brush != NULL)
        DeleteObject(Brush);
    if (Dc != NULL)
        ReleaseDC(Window, Dc);
    DestroyWindow(Window);
}

static BOOL GetFactory(void)
{
    IDXGIDevice *DxgiDevice = NULL;
    IDXGIAdapter *Adapter = NULL;
    HRESULT Result;

    Result = Device->QueryInterface(IID_IDXGIDevice, (void **)&DxgiDevice);
    ok(Result == S_OK, "No DXGI device: %08lx\n", Result);
    if (Result != S_OK)
        return FALSE;
    Result = DxgiDevice->GetAdapter(&Adapter);
    ok(Result == S_OK, "No adapter: %08lx\n", Result);
    DxgiDevice->Release();
    if (Result != S_OK)
        return FALSE;
    Result = Adapter->GetParent(IID_IDXGIFactory2, (void **)&Factory);
    ok(Result == S_OK, "No factory: %08lx\n", Result);
    Adapter->Release();
    return Result == S_OK;
}

static void TestFrames(DEVMODEW *Smaller)
{
    HRESULT Result;

    Result = CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION,
                          &Device, NULL, &Context);
    if (Result != S_OK)
        Result = CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION,
                              &Device, NULL, &Context);
    ok(Result == S_OK, "No device: %08lx\n", Result);
    if (Result != S_OK)
        return;
    if (GetFactory())
    {
        TestFrame("copied frame", DXGI_SWAP_EFFECT_DISCARD, 0, FALSE, Smaller);
        TestFrame("flipped frame", DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, 0, FALSE, Smaller);
        TestFrame("flipped frame that is discarded", DXGI_SWAP_EFFECT_FLIP_DISCARD, 0, FALSE, Smaller);
        TestFrame("copied frame of a child", DXGI_SWAP_EFFECT_DISCARD, 0, TRUE, Smaller);
        TestFrame("flipped frame of a child", DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, 0, TRUE, Smaller);
        TestFrame("flipped frame without a GDI picture", DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, WS_EX_NOREDIRECTIONBITMAP, FALSE, Smaller);
        Factory->Release();
    }
    Context->Release();
    Device->Release();
}

START_TEST(mode_change_frame)
{
    DEVMODEW Current = {}, Smaller = {};
    WNDCLASSW Class = {};
    ATOM Atom;

    Flush = (HRESULT (WINAPI *)(void))GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    CreateDevice = (PFN_D3D11_CREATE_DEVICE)GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice");
    if (Flush == NULL || CreateDevice == NULL || Flush() != S_OK)
    {
        skip("No desktop composition or no Direct3D 11\n");
        return;
    }
    Current.dmSize = Smaller.dmSize = sizeof(DEVMODEW);
    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Current), "No current mode\n");
    for (DWORD Index = 0; EnumDisplaySettingsW(NULL, Index, &Smaller); Index++)
    {
        if (Smaller.dmPelsWidth < Current.dmPelsWidth && Smaller.dmPelsHeight < Current.dmPelsHeight &&
            Smaller.dmPelsWidth >= 640 && Smaller.dmPelsHeight >= 480 && Smaller.dmBitsPerPel == Current.dmBitsPerPel)
            break;
        Smaller.dmPelsWidth = 0;
    }
    if (Smaller.dmPelsWidth == 0)
    {
        skip("No smaller mode\n");
        return;
    }
    Smaller.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;

    Class.lpfnWndProc = FrameProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ModeChangeFrame";
    Atom = RegisterClassW(&Class);
    ok(Atom != 0, "RegisterClass failed, error %lu\n", GetLastError());
    if (Atom == 0)
        return;

    TestFrames(&Smaller);
    TestOpenGl(&Smaller);
    TestHeldDc(&Smaller);

    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
