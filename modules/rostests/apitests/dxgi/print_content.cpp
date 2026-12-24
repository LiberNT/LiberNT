/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which composed content PrintWindow copies
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <dwmapi.h>

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif
#ifndef WS_EX_NOREDIRECTIONBITMAP
#define WS_EX_NOREDIRECTIONBITMAP 0x00200000L
#endif

#define CLIENT_WIDTH 300
#define CLIENT_HEIGHT 200

typedef HRESULT (WINAPI *PFN_FLUSH)(void);
typedef HRESULT (WINAPI *PFN_SET_ATTRIBUTE)(HWND, DWORD, const void *, DWORD);
typedef HRESULT (WINAPI *PFN_CREATE_COMPOSITION)(IDXGIDevice *, REFIID, void **);

enum CONTENT
{
    FlipWindow,
    FlipChild,
    VisualBelow,
    VisualAbove,
};

struct PRINT_CASE
{
    const char *Name;
    DWORD Style;
    DWORD ExStyle;
    CONTENT Content;
    BOOL Half;
    BOOL Translucent;
    BOOL Covered;
};

static PFN_FLUSH Flush;
static PFN_SET_ATTRIBUTE SetAttribute;
static PFN_CREATE_COMPOSITION CreateComposition;
static ID3D11Device *Device;
static ID3D11DeviceContext *Context;
static IDXGIFactory2 *Factory;

static void Settle(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    ok(Flush() == S_OK, "DwmFlush failed\n");
}

static BOOL Near(COLORREF Color, COLORREF Expected)
{
    return abs(GetRValue(Color) - GetRValue(Expected)) <= 1 && abs(GetGValue(Color) - GetGValue(Expected)) <= 1 &&
           abs(GetBValue(Color) - GetBValue(Expected)) <= 1;
}

static IDXGISwapChain1 *CreateContent(const PRINT_CASE *Case, HWND Window, IDCompositionDevice **Composition,
                                      IDCompositionTarget **Target, IDCompositionVisual **Visual)
{
    const FLOAT Solid[4] = {0.0f, 1.0f, 0.0f, 1.0f}, Mixed[4] = {0.0f, 0.5f, 0.0f, 0.5f};
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    IDXGISwapChain1 *Chain = NULL;
    HRESULT Result;

    Desc.Width = Case->Half ? CLIENT_WIDTH / 2 : CLIENT_WIDTH;
    Desc.Height = CLIENT_HEIGHT;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    if (Case->Content == VisualBelow || Case->Content == VisualAbove)
    {
        IDXGIDevice *DxgiDevice = NULL;

        Desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        Result = Factory->CreateSwapChainForComposition(Device, &Desc, NULL, &Chain);
        ok(Result == S_OK, "%s: CreateSwapChainForComposition gives %08lx\n", Case->Name, Result);
        Device->QueryInterface(IID_IDXGIDevice, (void **)&DxgiDevice);
        Result = CreateComposition(DxgiDevice, IID_IDCompositionDevice, (void **)Composition);
        ok(Result == S_OK, "%s: DCompositionCreateDevice gives %08lx\n", Case->Name, Result);
        DxgiDevice->Release();
        if (Chain == NULL || *Composition == NULL)
            return Chain;
        ok((*Composition)->CreateTargetForHwnd(Window, Case->Content == VisualAbove, Target) == S_OK,
           "%s: no target\n", Case->Name);
        ok((*Composition)->CreateVisual(Visual) == S_OK, "%s: no visual\n", Case->Name);
        ok((*Visual)->SetContent(Chain) == S_OK, "%s: SetContent failed\n", Case->Name);
        ok((*Target)->SetRoot(*Visual) == S_OK, "%s: SetRoot failed\n", Case->Name);
        ok((*Composition)->Commit() == S_OK, "%s: Commit failed\n", Case->Name);
    }
    else
    {
        Result = Factory->CreateSwapChainForHwnd(Device, Window, &Desc, NULL, NULL, &Chain);
        ok(Result == S_OK, "%s: CreateSwapChainForHwnd gives %08lx\n", Case->Name, Result);
        if (Chain == NULL)
            return NULL;
    }
    for (int Frame = 0; Frame < 3; ++Frame)
    {
        ID3D11Texture2D *Buffer = NULL;
        ID3D11RenderTargetView *View = NULL;

        ok(Chain->GetBuffer(0, IID_ID3D11Texture2D, (void **)&Buffer) == S_OK, "%s: no buffer\n", Case->Name);
        ok(Device->CreateRenderTargetView(Buffer, NULL, &View) == S_OK, "%s: no view\n", Case->Name);
        Context->ClearRenderTargetView(View, Case->Translucent ? Mixed : Solid);
        View->Release();
        Buffer->Release();
        Result = Chain->Present(1, 0);
        ok(Result == S_OK, "%s: Present gives %08lx\n", Case->Name, Result);
        if (*Composition != NULL)
            ok((*Composition)->WaitForCommitCompletion() == S_OK, "%s: no commit\n", Case->Name);
        Settle();
    }
    return Chain;
}

static void CheckPrint(const PRINT_CASE *Case, HWND Window, HWND Printed, UINT Flags)
{
    const COLORREF Blue = RGB(0, 0, 255), White = RGB(255, 255, 255), Black = RGB(0, 0, 0);
    COLORREF Frame = Case->Translucent ? RGB(127, 255, 127) : RGB(0, 255, 0);
    COLORREF Back = (Case->ExStyle & WS_EX_NOREDIRECTIONBITMAP) ? Black : White;
    COLORREF Left, Right, Expected;
    RECT Bounds, All = {0, 0, 500, 400};
    POINT Origin = {0, 0};
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, All.right, All.bottom);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    HBRUSH Brush = CreateSolidBrush(Blue);

    GetWindowRect(Printed, &Bounds);
    ClientToScreen(Window, &Origin);
    if (Flags & PW_CLIENTONLY)
    {
        POINT Client = {0, 0};

        ClientToScreen(Printed, &Client);
        Origin.x -= Client.x;
        Origin.y -= Client.y;
    }
    else
    {
        Origin.x -= Bounds.left;
        Origin.y -= Bounds.top;
    }
    FillRect(Memory, &All, Brush);
    ok(PrintWindow(Printed, Memory, Flags), "%s, flags %u: PrintWindow failed\n", Case->Name, Flags);
    Left = GetPixel(Memory, Origin.x + CLIENT_WIDTH / 4, Origin.y + CLIENT_HEIGHT / 2);
    Right = GetPixel(Memory, Origin.x + CLIENT_WIDTH * 3 / 4, Origin.y + CLIENT_HEIGHT / 2);
    Expected = (Flags & PW_RENDERFULLCONTENT) ? Frame : Back;
    ok(Near(Left, Expected), "%s, flags %u: the left half is %06lx, expected %06lx\n", Case->Name, Flags, Left, Expected);
    if (Case->Half)
        Expected = Back;
    ok(Near(Right, Expected), "%s, flags %u: the right half is %06lx, expected %06lx\n", Case->Name, Flags, Right,
       Expected);
    ok(GetPixel(Memory, All.right - 1, All.bottom - 1) == Blue, "%s, flags %u: drew outside the window\n", Case->Name,
       Flags);
    DeleteObject(Brush);
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}

static void TestPrint(const PRINT_CASE *Case, UINT Flags)
{
    IDCompositionDevice *Composition = NULL;
    IDCompositionTarget *Target = NULL;
    IDCompositionVisual *Visual = NULL;
    IDXGISwapChain1 *Chain;
    RECT Rect = {0, 0, CLIENT_WIDTH, CLIENT_HEIGHT};
    BOOL NoTransitions = TRUE;
    HWND Window, Content, Cover = NULL;

    AdjustWindowRectEx(&Rect, Case->Style, FALSE, Case->ExStyle);
    Window = CreateWindowExW(WS_EX_TOPMOST | Case->ExStyle, L"PrintContent", L"Print content", Case->Style, 100, 100,
                             Rect.right - Rect.left, Rect.bottom - Rect.top, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "%s: CreateWindowExW failed: %lu\n", Case->Name, GetLastError());
    if (Window == NULL)
        return;
    SetAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransitions, sizeof(NoTransitions));
    Content = Window;
    if (Case->Content == FlipChild)
        Content = CreateWindowExW(0, L"PrintContent", L"", WS_CHILD | WS_VISIBLE, 0, 0, CLIENT_WIDTH, CLIENT_HEIGHT,
                                  Window, NULL, GetModuleHandleW(NULL), NULL);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    Settle();
    Chain = CreateContent(Case, Content, &Composition, &Target, &Visual);
    if (Case->Covered)
    {
        Cover = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"PrintContent", L"", WS_POPUP, 80, 80, 450, 350, NULL,
                                NULL, GetModuleHandleW(NULL), NULL);
        SetAttribute(Cover, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransitions, sizeof(NoTransitions));
        ShowWindow(Cover, SW_SHOWNOACTIVATE);
        UpdateWindow(Cover);
        Settle();
        Settle();
    }
    if (Chain != NULL)
    {
        CheckPrint(Case, Content, Window, Flags);
        if (Content != Window)
            CheckPrint(Case, Content, Content, Flags);
        CheckPrint(Case, Content, Window, Flags);
    }
    if (Cover != NULL)
        DestroyWindow(Cover);
    if (Target != NULL)
        Target->Release();
    if (Visual != NULL)
        Visual->Release();
    if (Composition != NULL)
        Composition->Release();
    if (Chain != NULL)
        Chain->Release();
    Context->ClearState();
    Context->Flush();
    DestroyWindow(Window);
    Settle();
}

START_TEST(print_content)
{
    static const PRINT_CASE Cases[] =
    {
        {"flip", WS_OVERLAPPEDWINDOW, 0, FlipWindow, FALSE, FALSE, FALSE},
        {"flip, popup", WS_POPUP, 0, FlipWindow, FALSE, FALSE, FALSE},
        {"flip, covered", WS_OVERLAPPEDWINDOW, 0, FlipWindow, FALSE, FALSE, TRUE},
        {"flip, no redirection", WS_OVERLAPPEDWINDOW, WS_EX_NOREDIRECTIONBITMAP, FlipWindow, FALSE, FALSE, FALSE},
        {"flip in a child", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 0, FlipChild, FALSE, FALSE, FALSE},
        {"visual", WS_OVERLAPPEDWINDOW, 0, VisualBelow, FALSE, FALSE, FALSE},
        {"visual, half", WS_OVERLAPPEDWINDOW, 0, VisualBelow, TRUE, FALSE, FALSE},
        {"topmost visual, half", WS_POPUP, 0, VisualAbove, TRUE, FALSE, FALSE},
        {"topmost visual, translucent", WS_OVERLAPPEDWINDOW, 0, VisualAbove, TRUE, TRUE, FALSE},
        {"visual, covered", WS_OVERLAPPEDWINDOW, 0, VisualAbove, TRUE, FALSE, TRUE},
        {"visual, no redirection", WS_OVERLAPPEDWINDOW, WS_EX_NOREDIRECTIONBITMAP, VisualAbove, TRUE, FALSE, FALSE},
    };
    PFN_D3D11_CREATE_DEVICE CreateDevice;
    IDXGIDevice *DxgiDevice = NULL;
    IDXGIAdapter *Adapter = NULL;
    WNDCLASSW Class = {};
    HRESULT Result;

    Flush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    SetAttribute = (PFN_SET_ATTRIBUTE)GetProcAddress(GetModuleHandleW(L"dwmapi.dll"), "DwmSetWindowAttribute");
    if (Flush == NULL || SetAttribute == NULL || Flush() != S_OK)
    {
        skip("The desktop is not composed\n");
        return;
    }
    CreateDevice = (PFN_D3D11_CREATE_DEVICE)GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice");
    CreateComposition = (PFN_CREATE_COMPOSITION)GetProcAddress(LoadLibraryW(L"dcomp.dll"), "DCompositionCreateDevice");
    ok(CreateDevice != NULL && CreateComposition != NULL, "Exports are missing\n");
    if (CreateDevice == NULL || CreateComposition == NULL)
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
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"PrintContent";
    RegisterClassW(&Class);
    if (Factory != NULL)
    {
        for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
        {
            for (UINT Flags = 0; Flags <= (PW_CLIENTONLY | PW_RENDERFULLCONTENT); ++Flags)
                TestPrint(&Cases[Index], Flags);
        }
        Factory->Release();
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    Context->Release();
    Device->Release();
}
