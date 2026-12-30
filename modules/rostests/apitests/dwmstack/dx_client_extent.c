/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests DWM redraw when a DirectX client extent shrinks or differs from its backing surface
 * COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dwmapi.h>

#define LOWER_X      120
#define LOWER_Y      120
#define LOWER_SIZE   280
#define UPPER_X      140
#define UPPER_Y      140
#define FULL_SIZE    200
#define SMALL_SIZE   100
#define INNER_PT     50
#define OUTER_PT     150

typedef BOOL (WINAPI *PSETPROCESSDPIAWARENESSCONTEXT)(DPI_AWARENESS_CONTEXT);

static const WCHAR LowerClassName[] = L"DwmStackDxExtentLower";
static const WCHAR UpperClassName[] = L"DwmStackDxExtentUpper";

static void
UsePhysicalPixels(void)
{
    HMODULE User32 = GetModuleHandleW(L"user32.dll");
    PSETPROCESSDPIAWARENESSCONTEXT SetContext = User32 ?
        (PSETPROCESSDPIAWARENESSCONTEXT)GetProcAddress(User32, "SetProcessDpiAwarenessContext") : NULL;

    if (SetContext != NULL)
        SetContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    else
        SetProcessDPIAware();
}

static LRESULT CALLBACK
LowerWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        HBRUSH Brush = CreateSolidBrush(RGB(255, 0, 0));

        FillRect(Dc, &Paint.rcPaint, Brush);
        DeleteObject(Brush);
        EndPaint(Window, &Paint);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static LRESULT CALLBACK
UpperWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
PumpMessages(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static HRESULT
FlushComposition(void)
{
    PumpMessages();
    return DwmFlush();
}

static BOOL
PixelNear(COLORREF Actual, COLORREF Expected)
{
    return Actual != CLR_INVALID &&
           abs((int)GetRValue(Actual) - (int)GetRValue(Expected)) <= 8 &&
           abs((int)GetGValue(Actual) - (int)GetGValue(Expected)) <= 8 &&
           abs((int)GetBValue(Actual) - (int)GetBValue(Expected)) <= 8;
}

static COLORREF
ReadScreenPixel(int X, int Y)
{
    HDC Screen = GetDC(NULL);
    COLORREF Pixel = CLR_INVALID;

    if (Screen)
    {
        Pixel = GetPixel(Screen, X, Y);
        ReleaseDC(NULL, Screen);
    }
    return Pixel;
}

static BOOL
WaitForScreenPixel(int X, int Y, COLORREF Expected, COLORREF *Observed)
{
    DWORD Start = GetTickCount();

    do
    {
        *Observed = ReadScreenPixel(X, Y);
        if (PixelNear(*Observed, Expected))
            return TRUE;
        PumpMessages();
        DwmFlush();
        Sleep(10);
    } while (GetTickCount() - Start < 2000);
    return FALSE;
}

static BOOL
PresentSolidColor(ID3D11Device *Device, ID3D11DeviceContext *Context, IDXGISwapChain1 *Chain, const FLOAT Color[4])
{
    ID3D11Texture2D *BackBuffer = NULL;
    ID3D11RenderTargetView *Rtv = NULL;
    HRESULT Hr;

    Hr = IDXGISwapChain1_GetBuffer(Chain, 0, &IID_ID3D11Texture2D, (void **)&BackBuffer);
    ok(Hr == S_OK && BackBuffer != NULL, "GetBuffer failed: %#lx\n", Hr);
    if (FAILED(Hr) || !BackBuffer)
        return FALSE;

    Hr = ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)BackBuffer, NULL, &Rtv);
    ID3D11Texture2D_Release(BackBuffer);
    ok(Hr == S_OK && Rtv != NULL, "CreateRenderTargetView failed: %#lx\n", Hr);
    if (FAILED(Hr) || !Rtv)
        return FALSE;

    ID3D11DeviceContext_ClearRenderTargetView(Context, Rtv, Color);
    ID3D11RenderTargetView_Release(Rtv);

    Hr = IDXGISwapChain1_Present(Chain, 0, 0);
    ok(Hr == S_OK, "Present failed: %#lx\n", Hr);
    return SUCCEEDED(Hr);
}

START_TEST(dx_client_extent)
{
    static const FLOAT Blue[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    static const FLOAT Green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    WNDCLASSW LowerClass = {0}, UpperClass = {0};
    DXGI_SWAP_CHAIN_DESC1 Desc = {0};
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    IDXGIDevice *DxgiDevice = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIFactory2 *Factory = NULL;
    IDXGISwapChain1 *Chain = NULL;
    HWND Lower = NULL, Upper = NULL;
    COLORREF Pixel = CLR_INVALID;
    HRESULT Hr;

    UsePhysicalPixels();
    Hr = DwmFlush();
    if (Hr == DWM_E_COMPOSITIONDISABLED)
    {
        skip("Composition is disabled\n");
        return;
    }
    ok(SUCCEEDED(Hr), "Initial DwmFlush failed: %#lx\n", Hr);

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                           NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(Hr))
    {
        skip("Hardware D3D11 unavailable: %#lx\n", Hr);
        return;
    }

    Hr = ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&DxgiDevice);
    if (SUCCEEDED(Hr) && DxgiDevice)
        Hr = IDXGIDevice_GetAdapter(DxgiDevice, &Adapter);
    if (SUCCEEDED(Hr) && Adapter)
        Hr = IDXGIAdapter_GetParent(Adapter, &IID_IDXGIFactory2, (void **)&Factory);
    ok(SUCCEEDED(Hr) && Factory != NULL, "IDXGIFactory2 lookup failed: %#lx\n", Hr);

    LowerClass.lpfnWndProc = LowerWndProc;
    LowerClass.hInstance = GetModuleHandleW(NULL);
    LowerClass.lpszClassName = LowerClassName;
    UpperClass.lpfnWndProc = UpperWndProc;
    UpperClass.hInstance = GetModuleHandleW(NULL);
    UpperClass.lpszClassName = UpperClassName;
    ok(RegisterClassW(&LowerClass) != 0, "RegisterClassW Lower failed: %lu\n", GetLastError());
    ok(RegisterClassW(&UpperClass) != 0, "RegisterClassW Upper failed: %lu\n", GetLastError());

    Lower = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, LowerClassName, L"dx extent lower",
                            WS_POPUP | WS_VISIBLE, LOWER_X, LOWER_Y, LOWER_SIZE, LOWER_SIZE,
                            NULL, NULL, LowerClass.hInstance, NULL);
    Upper = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, UpperClassName, L"dx extent upper",
                            WS_POPUP | WS_VISIBLE, UPPER_X, UPPER_Y, FULL_SIZE, FULL_SIZE,
                            NULL, NULL, UpperClass.hInstance, NULL);
    ok(Lower != NULL && Upper != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!Lower || !Upper || !Factory)
        goto Cleanup;

    SetWindowPos(Upper, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    UpdateWindow(Lower);
    UpdateWindow(Upper);
    ok(SUCCEEDED(FlushComposition()), "DwmFlush after window creation failed\n");

    Desc.Width = SMALL_SIZE;
    Desc.Height = SMALL_SIZE;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.Scaling = DXGI_SCALING_STRETCH;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    Hr = IDXGIFactory2_CreateSwapChainForHwnd(Factory, (IUnknown *)Device, Upper, &Desc, NULL, NULL, &Chain);
    ok(Hr == S_OK && Chain != NULL, "CreateSwapChainForHwnd failed: %#lx\n", Hr);
    if (!Chain)
        goto Cleanup;

    if (PresentSolidColor(Device, Context, Chain, Blue))
    {
        ok(WaitForScreenPixel(UPPER_X + OUTER_PT, UPPER_Y + OUTER_PT, RGB(0, 0, 255), &Pixel),
           "initial stretched DX extent showed %#lx instead of blue\n", Pixel);
        ok(SUCCEEDED(FlushComposition()), "DwmFlush after initial blue failed\n");
    }

    if (PresentSolidColor(Device, Context, Chain, Green))
    {
        ok(WaitForScreenPixel(UPPER_X + INNER_PT, UPPER_Y + INNER_PT, RGB(0, 255, 0), &Pixel),
           "steady-state inner client showed %#lx instead of green\n", Pixel);
        ok(WaitForScreenPixel(UPPER_X + OUTER_PT, UPPER_Y + OUTER_PT, RGB(0, 255, 0), &Pixel),
           "steady-state outer drawn client showed %#lx instead of green\n", Pixel);
    }

    Hr = IDXGISwapChain1_ResizeBuffers(Chain, 0, FULL_SIZE, FULL_SIZE, DXGI_FORMAT_UNKNOWN, 0);
    ok(Hr == S_OK, "ResizeBuffers(200x200) failed: %#lx\n", Hr);
    if (SUCCEEDED(Hr) && PresentSolidColor(Device, Context, Chain, Blue))
    {
        ok(WaitForScreenPixel(UPPER_X + OUTER_PT, UPPER_Y + OUTER_PT, RGB(0, 0, 255), &Pixel),
           "full backing blue frame showed %#lx\n", Pixel);
        ok(SUCCEEDED(FlushComposition()), "DwmFlush before shrink failed\n");

        ok(SetWindowPos(Upper, NULL, 0, 0, SMALL_SIZE, SMALL_SIZE, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE),
           "SetWindowPos shrink failed: %lu\n", GetLastError());
        ok(SUCCEEDED(FlushComposition()), "DwmFlush after shrink failed\n");

        ok(WaitForScreenPixel(UPPER_X + INNER_PT, UPPER_Y + INNER_PT, RGB(0, 0, 255), &Pixel),
           "shrunk DX client showed %#lx instead of blue\n", Pixel);
        ok(WaitForScreenPixel(UPPER_X + OUTER_PT, UPPER_Y + OUTER_PT, RGB(255, 0, 0), &Pixel),
           "uncovered area after client shrink showed %#lx instead of lower red window\n", Pixel);

        if (PresentSolidColor(Device, Context, Chain, Green))
        {
            ok(WaitForScreenPixel(UPPER_X + INNER_PT, UPPER_Y + INNER_PT, RGB(0, 255, 0), &Pixel),
               "shrunk DX client update showed %#lx instead of green\n", Pixel);
            ok(WaitForScreenPixel(UPPER_X + OUTER_PT, UPPER_Y + OUTER_PT, RGB(255, 0, 0), &Pixel),
               "uncovered area after shrunk DX present showed %#lx instead of lower red window\n", Pixel);
        }
    }

Cleanup:
    if (Chain)
        IDXGISwapChain1_Release(Chain);
    if (Upper)
        DestroyWindow(Upper);
    if (Lower)
        DestroyWindow(Lower);
    UnregisterClassW(UpperClassName, UpperClass.hInstance);
    UnregisterClassW(LowerClassName, LowerClass.hInstance);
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
}
