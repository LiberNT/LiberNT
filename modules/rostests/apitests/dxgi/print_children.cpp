/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test PrintWindow and GDI reads with Direct3D frames in child windows
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define WIDL_EXPLICIT_AGGREGATE_RETURNS
#include <apitest.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dwmapi.h>

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 2
#endif

#define WIDTH 320
#define HEIGHT 240
#define STEP 40

typedef HRESULT (WINAPI *PFN_FLUSH)(void);
typedef HRESULT (WINAPI *PFN_SET_ATTRIBUTE)(HWND, DWORD, const void *, DWORD);

enum CONTENT { None, Paint, Blt, Flip };

struct WINDOW_CASE
{
    CONTENT Content;
    int Parent;
    LONG x, y, cx, cy;
    COLORREF Color;
};

/* The first window is the top-level one. A later window lies above its earlier siblings. */
struct PRINT_CASE
{
    const char *Name;
    UINT Count;
    WINDOW_CASE Windows[4];
};

static PFN_FLUSH Flush;
static ID3D11Device *Device;
static ID3D11DeviceContext *Context;
static IDXGIFactory2 *Factory;

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_ERASEBKGND)
    {
        RECT Client;
        HBRUSH Brush = CreateSolidBrush((COLORREF)GetWindowLongPtrW(Window, GWLP_USERDATA));

        GetClientRect(Window, &Client);
        FillRect((HDC)WParam, &Client, Brush);
        DeleteObject(Brush);
        return 1;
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

static void PresentColor(const char *Name, IDXGISwapChain1 *Chain, COLORREF Value)
{
    const FLOAT Color[4] = { GetRValue(Value) / 255.0f, GetGValue(Value) / 255.0f, GetBValue(Value) / 255.0f, 1.0f };
    ID3D11Texture2D *Buffer = NULL;
    ID3D11RenderTargetView *View = NULL;

    ok(Chain->GetBuffer(0, IID_PPV_ARGS(&Buffer)) == S_OK, "%s: no buffer\n", Name);
    ok(Device->CreateRenderTargetView(Buffer, NULL, &View) == S_OK, "%s: no view\n", Name);
    Context->ClearRenderTargetView(View, Color);
    View->Release();
    Buffer->Release();
    ok(Chain->Present(1, 0) == S_OK, "%s: Present failed\n", Name);
    Settle();
}

static IDXGISwapChain1 *CreateChain(const char *Name, HWND Window, const WINDOW_CASE *Case)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    IDXGISwapChain1 *Chain = NULL;

    Desc.Width = Case->cx;
    Desc.Height = Case->cy;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = Case->Content == Flip ? 2 : 1;
    Desc.SwapEffect = Case->Content == Flip ? DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL : DXGI_SWAP_EFFECT_DISCARD;
    ok(Factory->CreateSwapChainForHwnd(Device, Window, &Desc, NULL, NULL, &Chain) == S_OK, "%s: no swap chain\n", Name);
    for (UINT Frame = 0; Chain && Frame < 2; ++Frame)
        PresentColor(Name, Chain, Case->Color);
    return Chain;
}

/* The print holds what the screen shows of the window */
static void CheckPrint(const char *Name, UINT Index, HWND Window, UINT Flags)
{
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, WIDTH, HEIGHT);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    RECT Bounds;

    GetWindowRect(Window, &Bounds);
    ok(PrintWindow(Window, Memory, Flags), "%s, window %u, flags %u: PrintWindow failed\n", Name, Index, Flags);
    for (LONG y = STEP / 2; y < Bounds.bottom - Bounds.top; y += STEP)
    {
        for (LONG x = STEP / 2; x < Bounds.right - Bounds.left; x += STEP)
        {
            const COLORREF Printed = GetPixel(Memory, x, y), Shown = GetPixel(Screen, Bounds.left + x, Bounds.top + y);

            ok(Printed == Shown, "%s, window %u, flags %u, %ld,%ld: printed %06lx, the screen shows %06lx\n",
               Name, Index, Flags, x, y, Printed, Shown);
        }
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}

static void CheckPrints(const PRINT_CASE *Case, const HWND *Windows)
{
    for (UINT Index = 0; Index < Case->Count; ++Index)
    {
        CheckPrint(Case->Name, Index, Windows[Index], PW_RENDERFULLCONTENT);
        CheckPrint(Case->Name, Index, Windows[Index], PW_RENDERFULLCONTENT | PW_CLIENTONLY);
    }
}

/* GDI reads the frames of a bit-block chain from the DC of any window in the tree, but not those of a flip chain */
static void CheckReads(const PRINT_CASE *Case, const HWND *Windows, IDXGISwapChain1 *const *Chains, COLORREF Change)
{
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 1, 1);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    RECT Bounds[ARRAYSIZE(Case->Windows)];

    for (UINT Index = 0; Index < Case->Count; ++Index)
    {
        GetWindowRect(Windows[Index], &Bounds[Index]);
        if (Chains[Index])
            PresentColor(Case->Name, Chains[Index], Case->Windows[Index].Color ^ Change);
    }
    for (UINT Index = 0; Index < Case->Count; ++Index)
    {
        HDC Dc = GetDC(Windows[Index]);

        for (LONG y = Bounds[0].top + STEP / 2; y < Bounds[0].bottom; y += STEP)
        {
            for (LONG x = Bounds[0].left + STEP / 2; x < Bounds[0].right; x += STEP)
            {
                const POINT Point = { x, y };
                COLORREF Shown, Expected, Read;
                UINT Above = Case->Count - 1;

                while (Above > 0 && !PtInRect(&Bounds[Above], Point))
                    --Above;
                Expected = Shown = Case->Windows[Above].Color;
                if (Chains[Above])
                    Shown ^= Change;
                if (Case->Windows[Above].Content == Blt)
                    Expected = Shown;
                Read = GetPixel(Screen, x, y);
                ok(Read == Shown, "%s, change %06lx, %ld,%ld: the screen shows %06lx, expected %06lx\n", Case->Name, Change,
                   x - Bounds[0].left, y - Bounds[0].top, Read, Shown);
                BitBlt(Memory, 0, 0, 1, 1, Dc, x - Bounds[Index].left, y - Bounds[Index].top, SRCCOPY);
                Read = GetPixel(Memory, 0, 0);
                ok(Read == Expected, "%s, change %06lx, window %u, %ld,%ld: BitBlt gives %06lx, expected %06lx\n", Case->Name,
                   Change, Index, x - Bounds[0].left, y - Bounds[0].top, Read, Expected);
                Read = GetPixel(Dc, x - Bounds[Index].left, y - Bounds[Index].top);
                ok(Read == (Above == Index ? Expected : CLR_INVALID),
                   "%s, change %06lx, window %u, %ld,%ld: GetPixel gives %06lx, expected %06lx\n", Case->Name, Change, Index,
                   x - Bounds[0].left, y - Bounds[0].top, Read, Above == Index ? Expected : CLR_INVALID);
            }
        }
        ReleaseDC(Windows[Index], Dc);
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}

static void TestCase(const PRINT_CASE *Case, PFN_SET_ATTRIBUTE SetAttribute)
{
    IDXGISwapChain1 *Chains[ARRAYSIZE(Case->Windows)] = {};
    HWND Windows[ARRAYSIZE(Case->Windows)] = {};
    const BOOL NoTransition = TRUE;
    HDC Screen;

    for (UINT Index = 0; Index < Case->Count; ++Index)
    {
        const WINDOW_CASE *Info = &Case->Windows[Index];

        Windows[Index] = CreateWindowExW(Index ? 0 : WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"PrintChildren", L"",
                                         (Index ? WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS : WS_POPUP) | WS_CLIPCHILDREN,
                                         Info->x, Info->y, Info->cx, Info->cy, Index ? Windows[Info->Parent] : NULL, NULL, NULL,
                                         NULL);
        SetWindowLongPtrW(Windows[Index], GWLP_USERDATA, Info->Color);
        SetWindowPos(Windows[Index], HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    SetAttribute(Windows[0], DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    ShowWindow(Windows[0], SW_SHOWNOACTIVATE);
    RedrawWindow(Windows[0], NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    Settle();
    for (UINT Index = 0; Index < Case->Count; ++Index)
    {
        if (Case->Windows[Index].Content == Blt || Case->Windows[Index].Content == Flip)
            Chains[Index] = CreateChain(Case->Name, Windows[Index], &Case->Windows[Index]);
    }
    Settle();
    Screen = GetDC(NULL);
    for (UINT Index = 0; Index < Case->Count; ++Index)
    {
        RECT Bounds;

        GetWindowRect(Windows[Index], &Bounds);
        ok(GetPixel(Screen, Bounds.left + 5, Bounds.top + 5) == Case->Windows[Index].Color,
           "%s: window %u is not on the screen\n", Case->Name, Index);
    }
    ReleaseDC(NULL, Screen);
    CheckPrints(Case, Windows);
    CheckReads(Case, Windows, Chains, RGB(255, 255, 255));
    CheckPrints(Case, Windows);
    CheckReads(Case, Windows, Chains, RGB(255, 0, 255));
    CheckReads(Case, Windows, Chains, 0);
    for (UINT Index = 0; Index < Case->Count; ++Index)
    {
        if (Chains[Index])
            Chains[Index]->Release();
    }
    Context->ClearState();
    Context->Flush();
    DestroyWindow(Windows[0]);
    Settle();
}

START_TEST(print_children)
{
    const COLORREF Red = RGB(255, 0, 0), Green = RGB(0, 255, 0), Blue = RGB(0, 0, 255), Yellow = RGB(255, 255, 0);
    const PRINT_CASE Cases[] =
    {
        { "two flip children", 3, { { Paint, 0, 100, 100, WIDTH, HEIGHT, Red }, { Flip, 0, 40, 40, 120, 160, Green },
                                    { Flip, 0, 200, 40, 80, 160, Blue } } },
        { "overlapping flip children", 3, { { Paint, 0, 100, 100, WIDTH, HEIGHT, Red }, { Flip, 0, 40, 40, 160, 160, Green },
                                            { Flip, 0, 120, 80, 160, 80, Blue } } },
        { "control above a flip window", 2, { { Flip, 0, 100, 100, WIDTH, HEIGHT, Red }, { Paint, 0, 80, 40, 160, 160, Green } } },
        { "control above a blt window", 2, { { Blt, 0, 100, 100, WIDTH, HEIGHT, Red }, { Paint, 0, 80, 40, 160, 160, Green } } },
        { "control above a flip child", 3, { { Paint, 0, 100, 100, WIDTH, HEIGHT, Red }, { Flip, 0, 40, 40, 160, 160, Green },
                                             { Paint, 0, 120, 80, 160, 80, Blue } } },
        { "flip child above a control", 3, { { Paint, 0, 100, 100, WIDTH, HEIGHT, Red }, { Paint, 0, 40, 40, 160, 160, Green },
                                             { Flip, 0, 120, 80, 160, 80, Blue } } },
        { "flip grandchild", 3, { { Paint, 0, 100, 100, WIDTH, HEIGHT, Red }, { Paint, 0, 40, 40, 200, 160, Green },
                                  { Flip, 1, 40, 40, 80, 80, Blue } } },
        { "flip window and child", 2, { { Flip, 0, 100, 100, WIDTH, HEIGHT, Red }, { Flip, 0, 80, 40, 160, 160, Green } } },
        { "blt window and flip child", 2, { { Blt, 0, 100, 100, WIDTH, HEIGHT, Red }, { Flip, 0, 80, 40, 160, 160, Green } } },
        { "blt window, control and flip grandchild", 3, { { Blt, 0, 100, 100, WIDTH, HEIGHT, Red },
                                                          { Paint, 0, 40, 40, 200, 160, Green },
                                                          { Flip, 1, 40, 40, 80, 80, Blue } } },
        { "flip window and blt child", 2, { { Flip, 0, 100, 100, WIDTH, HEIGHT, Red }, { Blt, 0, 80, 40, 160, 160, Green } } },
        { "blt and flip children", 3, { { Paint, 0, 100, 100, WIDTH, HEIGHT, Red }, { Blt, 0, 40, 40, 120, 160, Green },
                                        { Flip, 0, 200, 40, 80, 160, Blue } } },
        { "two blt children", 3, { { Paint, 0, 100, 100, WIDTH, HEIGHT, Red }, { Blt, 0, 40, 40, 120, 160, Green },
                                   { Blt, 0, 200, 40, 80, 160, Blue } } },
        { "overlapping blt children", 3, { { Paint, 0, 100, 100, WIDTH, HEIGHT, Red }, { Blt, 0, 40, 40, 160, 160, Green },
                                           { Blt, 0, 120, 80, 160, 80, Blue } } },
        { "control above a blt child", 3, { { Paint, 0, 100, 100, WIDTH, HEIGHT, Red }, { Blt, 0, 40, 40, 160, 160, Green },
                                            { Paint, 0, 120, 80, 160, 80, Blue } } },
        { "three blt levels", 3, { { Blt, 0, 100, 100, WIDTH, HEIGHT, Red }, { Blt, 0, 40, 40, 200, 160, Green },
                                   { Blt, 1, 40, 40, 80, 80, Yellow } } },
        { "three flip levels", 3, { { Flip, 0, 100, 100, WIDTH, HEIGHT, Red }, { Flip, 0, 40, 40, 200, 160, Green },
                                    { Flip, 1, 40, 40, 80, 80, Yellow } } },
    };
    PFN_SET_ATTRIBUTE SetAttribute;
    IDXGIDevice *Dxgi = NULL;
    IDXGIAdapter *Adapter = NULL;
    WNDCLASSW Class = {};
    HMODULE Dwm = LoadLibraryW(L"dwmapi.dll"), Direct3D = LoadLibraryW(L"d3d11.dll");
    PFN_D3D11_CREATE_DEVICE CreateDevice;
    HRESULT Result;

    Flush = (PFN_FLUSH)GetProcAddress(Dwm, "DwmFlush");
    SetAttribute = (PFN_SET_ATTRIBUTE)GetProcAddress(Dwm, "DwmSetWindowAttribute");
    CreateDevice = (PFN_D3D11_CREATE_DEVICE)GetProcAddress(Direct3D, "D3D11CreateDevice");
    if (!Flush || !SetAttribute || !CreateDevice || Flush() != S_OK)
    {
        skip("The desktop is not composed\n");
        return;
    }
    Result = CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION,
                          &Device, NULL, &Context);
    if (FAILED(Result))
        Result = CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION,
                              &Device, NULL, &Context);
    ok(Result == S_OK, "D3D11CreateDevice gives %08lx\n", Result);
    if (FAILED(Result))
        return;
    Device->QueryInterface(IID_PPV_ARGS(&Dxgi));
    Dxgi->GetAdapter(&Adapter);
    Result = Adapter->GetParent(IID_PPV_ARGS(&Factory));
    ok(Result == S_OK, "GetParent gives %08lx\n", Result);
    Adapter->Release();
    Dxgi->Release();
    Class.lpfnWndProc = WindowProc;
    Class.lpszClassName = L"PrintChildren";
    RegisterClassW(&Class);
    if (Factory)
    {
        for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
            TestCase(&Cases[Index], SetAttribute);
        Factory->Release();
    }
    UnregisterClassW(Class.lpszClassName, NULL);
    Context->Release();
    Device->Release();
}
