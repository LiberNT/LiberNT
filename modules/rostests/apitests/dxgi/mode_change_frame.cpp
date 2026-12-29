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

static void TestFrame(const char *Name, DXGI_SWAP_EFFECT Effect, DWORD ExStyle, BOOL Child, DEVMODEW *Smaller)
{
    static const FLOAT Green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    HINSTANCE Instance = GetModuleHandleW(NULL);
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    IDXGISwapChain1 *Chain = NULL;
    ID3D11Texture2D *Buffer = NULL;
    ID3D11RenderTargetView *View = NULL;
    HWND Top, Window;
    HRESULT Result;
    HBRUSH Brush;
    RECT Client;
    HDC Dc;

    Top = CreateWindowExW(ExStyle | WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"ModeChangeFrame", L"", WS_POPUP | WS_CLIPCHILDREN,
                          40, 40, 300, 200, NULL, NULL, Instance, NULL);
    ok(Top != NULL, "%s: CreateWindow failed, error %lu\n", Name, GetLastError());
    Window = Top;
    if (Child)
        Window = CreateWindowExW(0, L"ModeChangeFrame", L"", WS_CHILD | WS_VISIBLE, 100, 60, 80, 60, Top, NULL, Instance, NULL);
    ok(Window != NULL, "%s: CreateWindow failed, error %lu\n", Name, GetLastError());
    ShowWindow(Top, SW_SHOWNOACTIVATE);
    UpdateWindow(Top);
    UpdateWindow(Window);
    DispatchMessages();
    if (!(ExStyle & WS_EX_NOREDIRECTIONBITMAP))
    {
        Brush = CreateSolidBrush(GDI_COLOR);
        Dc = GetDC(Top);
        GetClientRect(Top, &Client);
        FillRect(Dc, &Client, Brush);
        GdiFlush();
        ReleaseDC(Top, Dc);
        DeleteObject(Brush);
    }

    GetClientRect(Window, &Client);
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
        ok(Chain->GetBuffer(0, IID_ID3D11Texture2D, (void **)&Buffer) == S_OK, "%s: GetBuffer failed\n", Name);
        ok(Device->CreateRenderTargetView(Buffer, NULL, &View) == S_OK, "%s: no view\n", Name);
        Context->ClearRenderTargetView(View, Green);
        View->Release();
        Buffer->Release();
        Result = Chain->Present(1, 0);
        ok(Result == S_OK, "%s: Present gives %08lx\n", Name, Result);
        DispatchMessages();
        CheckScreen(Name, "first mode", Window, FRAME_COLOR);
        CheckChange(Name, "smaller mode", Top, Window, Smaller);
        CheckChange(Name, "first mode again", Top, Window, NULL);
        Chain->Release();
        Context->ClearState();
        Context->Flush();
    }
    DestroyWindow(Top);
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
    HGLRC Gl;
    HWND Window;
    HDC Dc;

    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"ModeChangeFrame", L"", WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                             40, 40, 300, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "%s: CreateWindow failed, error %lu\n", Name, GetLastError());
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    DispatchMessages();
    Dc = GetDC(Window);
    Format.nSize = sizeof(Format);
    Format.nVersion = 1;
    Format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    Format.iPixelType = PFD_TYPE_RGBA;
    Format.cColorBits = 32;
    ok(SetPixelFormat(Dc, ChoosePixelFormat(Dc, &Format), &Format), "%s: SetPixelFormat failed, error %lu\n", Name, GetLastError());
    Gl = Create(Dc);
    ok(Gl != NULL, "%s: no context, error %lu\n", Name, GetLastError());
    if (Gl != NULL)
    {
        ok(Select(Dc, Gl), "%s: wglMakeCurrent failed, error %lu\n", Name, GetLastError());
        ClearColor(1.0f, 0.0f, 0.0f, 1.0f);
        Clear(GL_COLOR_BUFFER_BIT);
        ok(SwapBuffers(Dc), "%s: SwapBuffers failed, error %lu\n", Name, GetLastError());
        DispatchMessages();
        CheckScreen(Name, "frame before", Window, RGB(255, 0, 0));
        ClearColor(0.0f, 1.0f, 0.0f, 1.0f);
        Clear(GL_COLOR_BUFFER_BIT);
        ok(SwapBuffers(Dc), "%s: SwapBuffers failed, error %lu\n", Name, GetLastError());
        DispatchMessages();
        CheckScreen(Name, "first mode", Window, FRAME_COLOR);
        CheckChange(Name, "smaller mode", Window, Window, Smaller);
        CheckChange(Name, "first mode again", Window, Window, NULL);
        Select(NULL, NULL);
        Delete(Gl);
    }
    ReleaseDC(Window, Dc);
    DestroyWindow(Window);
}

static void TestHeldDc(DEVMODEW *Smaller)
{
    static const char Name[] = "DC held by a hidden window";
    HBRUSH Brush = CreateSolidBrush(FRAME_COLOR);
    RECT Area = {0, 0, 300, 200};
    LONG Result;
    HWND Window;
    ULONG Round;
    HDC Dc;

    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"ModeChangeFrame", L"", WS_POPUP,
                             40, 40, 300, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "%s: CreateWindow failed, error %lu\n", Name, GetLastError());
    Dc = GetDC(Window);
    for (Round = 0; Round < 2; Round++)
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
    ReleaseDC(Window, Dc);
    DestroyWindow(Window);
    DeleteObject(Brush);
}

START_TEST(mode_change_frame)
{
    DEVMODEW Current = {}, Smaller = {};
    WNDCLASSW Class = {};
    IDXGIDevice *DxgiDevice = NULL;
    IDXGIAdapter *Adapter = NULL;
    HRESULT Result;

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

    Result = CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION,
                          &Device, NULL, &Context);
    if (Result != S_OK)
        Result = CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION,
                              &Device, NULL, &Context);
    ok(Result == S_OK, "No device: %08lx\n", Result);
    if (Result != S_OK)
        return;
    ok(Device->QueryInterface(IID_IDXGIDevice, (void **)&DxgiDevice) == S_OK, "No DXGI device\n");
    ok(DxgiDevice->GetAdapter(&Adapter) == S_OK, "No adapter\n");
    ok(Adapter->GetParent(IID_IDXGIFactory2, (void **)&Factory) == S_OK, "No factory\n");

    Class.lpfnWndProc = FrameProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ModeChangeFrame";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed, error %lu\n", GetLastError());

    TestFrame("copied frame", DXGI_SWAP_EFFECT_DISCARD, 0, FALSE, &Smaller);
    TestFrame("flipped frame", DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, 0, FALSE, &Smaller);
    TestFrame("flipped frame that is discarded", DXGI_SWAP_EFFECT_FLIP_DISCARD, 0, FALSE, &Smaller);
    TestFrame("copied frame of a child", DXGI_SWAP_EFFECT_DISCARD, 0, TRUE, &Smaller);
    TestFrame("flipped frame of a child", DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, 0, TRUE, &Smaller);
    TestFrame("flipped frame without a GDI picture", DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, WS_EX_NOREDIRECTIONBITMAP, FALSE, &Smaller);

    TestOpenGl(&Smaller);
    TestHeldDc(&Smaller);

    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    Factory->Release();
    Adapter->Release();
    DxgiDevice->Release();
    Context->Release();
    Device->Release();
}
