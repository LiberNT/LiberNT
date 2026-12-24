/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The frame, place and Z order of a window while a Direct3D 9 device is fullscreen on it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

#define KEPT_STYLES (WS_CLIPSIBLINGS | WS_CLIPCHILDREN)

static HWND DeviceWindow;
static BOOL Recording;
static unsigned int StyleMessages, PlaceMessages;

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Recording && Window == DeviceWindow)
    {
        if (Message == WM_STYLECHANGING || Message == WM_STYLECHANGED)
            StyleMessages++;
        if (Message == WM_WINDOWPOSCHANGING || Message == WM_WINDOWPOSCHANGED || Message == WM_SIZE)
            PlaceMessages++;
    }
    return DefWindowProcA(Window, Message, WParam, LParam);
}

static void
Pump(void)
{
    MSG Message;

    while (PeekMessageA(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageA(&Message);
}

static void
CheckWindow(const char *Name, HWND Window, DWORD Style, DWORD ExStyle, BOOL FillsScreen, BOOL Frame)
{
    DWORD Current = GetWindowLongA(Window, GWL_STYLE), CurrentEx = GetWindowLongA(Window, GWL_EXSTYLE);
    LONG Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN);
    RECT Bounds, Client;

    ok(Current == Style, "%s: style %#lx, expected %#lx\n", Name, Current, Style);
    ok(CurrentEx == ExStyle, "%s: extended style %#lx, expected %#lx\n", Name, CurrentEx, ExStyle);
    if (!FillsScreen)
        return;
    GetWindowRect(Window, &Bounds);
    GetClientRect(Window, &Client);
    ok(Bounds.left == 0 && Bounds.top == 0 && Bounds.right == Width && Bounds.bottom == Height,
       "%s: window %ld,%ld-%ld,%ld\n", Name, Bounds.left, Bounds.top, Bounds.right, Bounds.bottom);
    ok((Client.right == Width && Client.bottom == Height) == !Frame, "%s: client %ldx%ld\n", Name, Client.right,
       Client.bottom);
}

static HRESULT
Reset(IDirect3DDevice9 *Device, const D3DPRESENT_PARAMETERS *Template, D3DDISPLAYMODEEX *Mode, BOOL Ex, BOOL Windowed)
{
    D3DPRESENT_PARAMETERS Parameters = *Template;

    if (Windowed)
    {
        Parameters.Windowed = TRUE;
        Parameters.BackBufferWidth = Parameters.BackBufferHeight = 64;
        Parameters.FullScreen_RefreshRateInHz = 0;
    }
    if (Ex)
        return IDirect3DDevice9Ex_ResetEx((IDirect3DDevice9Ex *)Device, &Parameters, Windowed ? NULL : Mode);
    return IDirect3DDevice9_Reset(Device, &Parameters);
}

static void
TestWindow(DWORD Style, DWORD ExStyle, BOOL Ex, BOOL Separate, DWORD Behavior)
{
    HRESULT (WINAPI *CreateEx)(UINT, IDirect3D9Ex **);
    D3DPRESENT_PARAMETERS Parameters = {0};
    D3DDISPLAYMODEEX Mode = {sizeof(Mode)};
    D3DDISPLAYMODE Current;
    IDirect3D9 *D3D = NULL;
    IDirect3DDevice9 *Device = NULL;
    HWND FocusWindow, Other;
    DWORD Framed, FramedEx, Bare, BareEx, Original, OriginalEx;
    BOOL Changes = !(Behavior & D3DCREATE_NOWINDOWCHANGES);
    HRESULT Result;

    winetest_push_context("Style %#lx/%#lx ex %d separate %d flags %#lx", Style, ExStyle, Ex, Separate, Behavior);
    if (Ex)
    {
        CreateEx = (void *)GetProcAddress(GetModuleHandleA("d3d9.dll"), "Direct3DCreate9Ex");
        CreateEx(D3D_SDK_VERSION, (IDirect3D9Ex **)&D3D);
    }
    else
    {
        D3D = Direct3DCreate9(D3D_SDK_VERSION);
    }
    DeviceWindow = CreateWindowExA(ExStyle, "FullscreenWindow", "device", Style, 20, 30, 500, 400, NULL, NULL, NULL, NULL);
    FocusWindow = DeviceWindow;
    if (Separate)
    {
        FocusWindow = CreateWindowA("FullscreenWindow", "focus", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 50, 300, 300,
                                    NULL, NULL, NULL, NULL);
    }
    Pump();
    Original = GetWindowLongA(DeviceWindow, GWL_STYLE);
    OriginalEx = GetWindowLongA(DeviceWindow, GWL_EXSTYLE);
    Framed = Original | WS_VISIBLE;
    FramedEx = OriginalEx | WS_EX_TOPMOST;
    Bare = (Original & KEPT_STYLES) | WS_VISIBLE;
    BareEx = (OriginalEx & ~WS_EX_OVERLAPPEDWINDOW) | WS_EX_TOPMOST;
    if (!Changes)
    {
        Framed = Bare = Original;
        FramedEx = BareEx = OriginalEx;
    }

    IDirect3D9_GetAdapterDisplayMode(D3D, D3DADAPTER_DEFAULT, &Current);
    Parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    Parameters.BackBufferFormat = Mode.Format = D3DFMT_X8R8G8B8;
    Parameters.BackBufferWidth = Mode.Width = Current.Width;
    Parameters.BackBufferHeight = Mode.Height = Current.Height;
    Parameters.FullScreen_RefreshRateInHz = Mode.RefreshRate = Current.RefreshRate;
    Mode.ScanLineOrdering = D3DSCANLINEORDERING_PROGRESSIVE;
    Parameters.hDeviceWindow = DeviceWindow;
    Behavior |= D3DCREATE_SOFTWARE_VERTEXPROCESSING;

    StyleMessages = PlaceMessages = 0;
    Recording = TRUE;
    if (Ex)
    {
        Result = IDirect3D9Ex_CreateDeviceEx((IDirect3D9Ex *)D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, FocusWindow,
                                             Behavior, &Parameters, &Mode, (IDirect3DDevice9Ex **)&Device);
    }
    else
    {
        Result = IDirect3D9_CreateDevice(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, FocusWindow, Behavior, &Parameters,
                                         &Device);
    }
    Recording = FALSE;
    ok(Result == D3D_OK, "CreateDevice: %#lx\n", Result);
    if (FAILED(Result))
        goto Done;
    if (!Separate && (Original & WS_VISIBLE))
    {
        ok(StyleMessages == 0, "%u style messages\n", StyleMessages);
        ok(PlaceMessages == 0, "%u size and position messages\n", PlaceMessages);
    }
    if (Ex && !(Original & WS_VISIBLE))
    {
        CheckWindow("created hidden", DeviceWindow, Bare & ~WS_VISIBLE, BareEx & ~WS_EX_TOPMOST, TRUE, FALSE);
        ok(Reset(Device, &Parameters, &Mode, Ex, TRUE) == D3D_OK, "Reset failed\n");
        CheckWindow("windowed hidden", DeviceWindow, Original, OriginalEx, FALSE, FALSE);
    }
    else
    {
        CheckWindow("created", DeviceWindow, Bare, BareEx, Changes, FALSE);
        ok(Reset(Device, &Parameters, &Mode, Ex, TRUE) == D3D_OK, "Reset failed\n");
        CheckWindow("windowed", DeviceWindow, Framed, FramedEx, FALSE, FALSE);
    }
    Pump();
    ok(Reset(Device, &Parameters, &Mode, Ex, FALSE) == D3D_OK, "Reset failed\n");
    CheckWindow("fullscreen again", DeviceWindow, Bare, BareEx, Changes, FALSE);

    if (Changes)
    {
        SetWindowLongA(DeviceWindow, GWL_STYLE, Framed);
        SetWindowPos(DeviceWindow, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        IDirect3DDevice9_Present(Device, NULL, NULL, NULL, NULL);
        ok(GetWindowLongA(DeviceWindow, GWL_STYLE) == Framed, "Present changed the style\n");
        ok(Reset(Device, &Parameters, &Mode, Ex, FALSE) == D3D_OK, "Reset failed\n");
        CheckWindow("stripped again", DeviceWindow, Bare, BareEx, TRUE, FALSE);
    }

    if (Separate)
    {
        Other = CreateWindowA("static", "other", WS_POPUP | WS_VISIBLE, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
        SetForegroundWindow(GetDesktopWindow());
        Pump();
        CheckWindow("focus lost", DeviceWindow, Framed | WS_MINIMIZE, FramedEx, FALSE, FALSE);
        ShowWindow(FocusWindow, SW_MINIMIZE);
        ShowWindow(FocusWindow, SW_RESTORE);
        SetForegroundWindow(FocusWindow);
        Pump();
        CheckWindow("focus back", DeviceWindow, Bare, BareEx, TRUE, FALSE);
        ok(Reset(Device, &Parameters, &Mode, Ex, FALSE) == D3D_OK, "Reset failed\n");
        CheckWindow("reset", DeviceWindow, Bare, BareEx, TRUE, FALSE);
        DestroyWindow(Other);
    }

    ok(IDirect3DDevice9_Release(Device) == 0, "The device is still referenced\n");
    CheckWindow("released", DeviceWindow, Framed, FramedEx, FALSE, FALSE);
Done:
    IDirect3D9_Release(D3D);
    if (Separate)
        DestroyWindow(FocusWindow);
    DestroyWindow(DeviceWindow);
    Pump();
    winetest_pop_context();
}

static void
TestForeground(BOOL Ex, BOOL Visible, UINT Leader)
{
    HRESULT (WINAPI *CreateEx)(UINT, IDirect3D9Ex **);
    D3DPRESENT_PARAMETERS Parameters = {0};
    D3DDISPLAYMODEEX Mode = {sizeof(Mode)};
    D3DDISPLAYMODE Current;
    IDirect3D9 *D3D = NULL;
    IDirect3DDevice9 *Device = NULL;
    DWORD Style = WS_OVERLAPPEDWINDOW | (Visible ? WS_VISIBLE : 0), Topmost;
    HWND FocusWindow, Other, Foreground;
    HRESULT Result;

    winetest_push_context("Ex %d visible %d foreground %u", Ex, Visible, Leader);
    DeviceWindow = CreateWindowA("FullscreenWindow", "device", Style, 0, 0, 300, 200, NULL, NULL, NULL, NULL);
    FocusWindow = CreateWindowA("FullscreenWindow", "focus", Style, 0, 0, 300, 200, NULL, NULL, NULL, NULL);
    Other = CreateWindowA("static", "other", WS_POPUP | WS_VISIBLE, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    Foreground = Leader == 0 ? DeviceWindow : Leader == 1 ? FocusWindow : Other;
    SetForegroundWindow(Foreground);
    Pump();
    ok(GetForegroundWindow() == Foreground, "The foreground did not change\n");

    if (Ex)
    {
        CreateEx = (void *)GetProcAddress(GetModuleHandleA("d3d9.dll"), "Direct3DCreate9Ex");
        CreateEx(D3D_SDK_VERSION, (IDirect3D9Ex **)&D3D);
    }
    else
    {
        D3D = Direct3DCreate9(D3D_SDK_VERSION);
    }
    IDirect3D9_GetAdapterDisplayMode(D3D, D3DADAPTER_DEFAULT, &Current);
    Parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    Parameters.BackBufferFormat = Mode.Format = D3DFMT_X8R8G8B8;
    Parameters.BackBufferWidth = Mode.Width = Current.Width;
    Parameters.BackBufferHeight = Mode.Height = Current.Height;
    Parameters.FullScreen_RefreshRateInHz = Mode.RefreshRate = Current.RefreshRate;
    Mode.ScanLineOrdering = D3DSCANLINEORDERING_PROGRESSIVE;
    Parameters.hDeviceWindow = DeviceWindow;
    if (Ex)
    {
        Result = IDirect3D9Ex_CreateDeviceEx((IDirect3D9Ex *)D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, FocusWindow,
                                             D3DCREATE_HARDWARE_VERTEXPROCESSING, &Parameters, &Mode,
                                             (IDirect3DDevice9Ex **)&Device);
    }
    else
    {
        Result = IDirect3D9_CreateDevice(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, FocusWindow,
                                         D3DCREATE_HARDWARE_VERTEXPROCESSING, &Parameters, &Device);
    }
    ok(Result == D3D_OK, "CreateDevice: %#lx\n", Result);
    if (SUCCEEDED(Result))
    {
        Topmost = Leader == 1 ? WS_EX_TOPMOST : 0;
        ok((GetWindowLongA(DeviceWindow, GWL_EXSTYLE) & WS_EX_TOPMOST) == Topmost, "Topmost is not %#lx\n", Topmost);
        ok(IsWindowVisible(DeviceWindow) == (Visible || Topmost), "Visible: %d\n", IsWindowVisible(DeviceWindow));
        ok(GetForegroundWindow() == FocusWindow, "The focus window is not in the foreground\n");
        IDirect3DDevice9_Release(Device);
    }
    IDirect3D9_Release(D3D);
    DestroyWindow(DeviceWindow);
    DestroyWindow(FocusWindow);
    DestroyWindow(Other);
    Pump();
    winetest_pop_context();
}

START_TEST(fullscreen_window)
{
    WNDCLASSA Class = {0};
    UINT Case;

    Class.lpfnWndProc = WindowProc;
    Class.lpszClassName = "FullscreenWindow";
    RegisterClassA(&Class);

    TestWindow(WS_OVERLAPPEDWINDOW, 0, FALSE, FALSE, 0);
    TestWindow(WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, FALSE, FALSE, 0);
    TestWindow(WS_OVERLAPPEDWINDOW | WS_VISIBLE, WS_EX_CLIENTEDGE | WS_EX_ACCEPTFILES, FALSE, FALSE, 0);
    TestWindow(WS_CAPTION | WS_SYSMENU | WS_VISIBLE, 0, FALSE, FALSE, 0);
    TestWindow(WS_POPUP | WS_CAPTION | WS_CLIPCHILDREN | WS_VISIBLE, 0, FALSE, FALSE, 0);
    TestWindow(WS_POPUP | WS_VISIBLE, 0, FALSE, FALSE, 0);
    TestWindow(WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, FALSE, FALSE, D3DCREATE_NOWINDOWCHANGES);
    TestWindow(WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, FALSE, TRUE, 0);
    TestWindow(WS_OVERLAPPEDWINDOW, 0, TRUE, FALSE, 0);
    TestWindow(WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, TRUE, FALSE, 0);
    TestWindow(WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, TRUE, TRUE, 0);
    for (Case = 0; Case < 12; Case++)
        TestForeground((Case & 1) != 0, (Case & 2) != 0, Case / 4);
    UnregisterClassA("FullscreenWindow", NULL);
}
