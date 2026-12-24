/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which presented frames a read of the window's own pixels returns
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dwmapi.h>

typedef HRESULT (WINAPI *PFN_FLUSH)(void);
typedef HRESULT (WINAPI *PFN_SET_ATTRIBUTE)(HWND, DWORD, const void *, DWORD);

static PFN_FLUSH Flush;
static PFN_SET_ATTRIBUTE SetAttribute;
static PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN CreateDevice;

static void CheckReads(const char *Name, HWND Window, BOOL Readable)
{
    const COLORREF Green = RGB(0, 255, 0), White = RGB(255, 255, 255);
    const COLORREF Expected = Readable ? Green : White;
    RECT Client, Frame;
    POINT Origin = {0, 0};
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 1, 1);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    COLORREF Color;

    GetClientRect(Window, &Client);
    GetWindowRect(Window, &Frame);
    ClientToScreen(Window, &Origin);
    Color = GetPixel(Screen, Origin.x + Client.right / 2, Origin.y + Client.bottom / 2);
    ok(Color == Green, "%s: the screen shows %06lx\n", Name, Color);
    for (int Whole = 0; Whole < 2; ++Whole)
    {
        HDC Dc = Whole ? GetWindowDC(Window) : GetDC(Window);
        int X = Client.right / 2 + (Whole ? Origin.x - Frame.left : 0);
        int Y = Client.bottom / 2 + (Whole ? Origin.y - Frame.top : 0);

        Color = GetPixel(Dc, X, Y);
        ok(Color == Expected, "%s: GetPixel on the %s DC gives %06lx, expected %06lx\n", Name,
           Whole ? "window" : "client", Color, Expected);
        ok(BitBlt(Memory, 0, 0, 1, 1, Dc, X, Y, SRCCOPY), "%s: BitBlt failed: %lu\n", Name, GetLastError());
        Color = GetPixel(Memory, 0, 0);
        ok(Color == Expected, "%s: BitBlt from the %s DC gives %06lx, expected %06lx\n", Name,
           Whole ? "window" : "client", Color, Expected);
        ReleaseDC(Window, Dc);
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}

static void TestPresent(const char *Name, DWORD Style, DXGI_SWAP_EFFECT Effect, BOOL Readable)
{
    const FLOAT Color[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    DXGI_SWAP_CHAIN_DESC Desc = {};
    IDXGISwapChain *Chain = NULL;
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    HRESULT Result;
    BOOL NoTransitions = TRUE;
    HWND Window = CreateWindowExW(WS_EX_TOPMOST, L"WindowRead", L"Window read", Style, 100, 100, 400, 300, NULL, NULL,
                                  GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "%s: CreateWindowExW failed: %lu\n", Name, GetLastError());
    if (Window == NULL)
        return;
    Result = SetAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransitions, sizeof(NoTransitions));
    ok(Result == S_OK, "%s: DwmSetWindowAttribute gives %08lx\n", Name, Result);
    ShowWindow(Window, SW_SHOW);
    UpdateWindow(Window);
    Desc.BufferCount = 2;
    Desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.OutputWindow = Window;
    Desc.SampleDesc.Count = 1;
    Desc.Windowed = TRUE;
    Desc.SwapEffect = Effect;
    Result = CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Desc, &Chain, &Device,
                          NULL, &Context);
    if (FAILED(Result))
        Result = CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Desc, &Chain, &Device,
                              NULL, &Context);
    ok(Result == S_OK, "%s: D3D11CreateDeviceAndSwapChain gives %08lx\n", Name, Result);
    if (SUCCEEDED(Result))
    {
        for (int Frame = 0; Frame < 4; ++Frame)
        {
            ID3D11Texture2D *Buffer = NULL;
            ID3D11RenderTargetView *View = NULL;

            ok(Chain->GetBuffer(0, IID_ID3D11Texture2D, (void **)&Buffer) == S_OK, "%s: GetBuffer failed\n", Name);
            ok(Device->CreateRenderTargetView(Buffer, NULL, &View) == S_OK, "%s: no view\n", Name);
            Context->ClearRenderTargetView(View, Color);
            View->Release();
            Buffer->Release();
            Result = Chain->Present(1, 0);
            ok(Result == S_OK, "%s: Present gives %08lx\n", Name, Result);
            ok(Flush() == S_OK, "%s: DwmFlush failed\n", Name);
        }
        CheckReads(Name, Window, Readable);
        Chain->Release();
        Context->Release();
        Device->Release();
    }
    DestroyWindow(Window);
}

START_TEST(window_read)
{
    WNDCLASSW Class = {};

    Flush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    SetAttribute = (PFN_SET_ATTRIBUTE)GetProcAddress(GetModuleHandleW(L"dwmapi.dll"), "DwmSetWindowAttribute");
    if (Flush == NULL || SetAttribute == NULL || Flush() != S_OK)
    {
        skip("The desktop is not composed\n");
        return;
    }
    CreateDevice = (PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN)GetProcAddress(LoadLibraryW(L"d3d11.dll"),
                                                                          "D3D11CreateDeviceAndSwapChain");
    ok(CreateDevice != NULL, "D3D11CreateDeviceAndSwapChain is missing\n");
    if (CreateDevice == NULL)
        return;
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"WindowRead";
    RegisterClassW(&Class);
    TestPresent("blt, caption", WS_OVERLAPPEDWINDOW, DXGI_SWAP_EFFECT_DISCARD, TRUE);
    TestPresent("blt, popup", WS_POPUP, DXGI_SWAP_EFFECT_DISCARD, TRUE);
    TestPresent("flip, caption", WS_OVERLAPPEDWINDOW, DXGI_SWAP_EFFECT_FLIP_DISCARD, FALSE);
    TestPresent("flip, popup", WS_POPUP, DXGI_SWAP_EFFECT_FLIP_DISCARD, FALSE);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
