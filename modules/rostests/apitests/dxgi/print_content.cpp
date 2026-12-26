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

enum
{
    TARGET_VIEWPORT = 1,
    TARGET_ORIGIN = 2,
    TARGET_SCALE = 4,
    TARGET_MIRROR = 8,
    TARGET_WORLD = 16,
    TARGET_CLIP = 32
};

typedef struct _PRINT_TARGET
{
    const char *Name;
    UINT Change;
} PRINT_TARGET;

/* The full content of a visible window ignores the coordinates and the clip region of the target. A mirrored target gets
 * a picture that is not mirrored. */
static void CheckTarget(HWND Window, const char *Name, const PRINT_TARGET *Target, UINT Flags, COLORREF Left,
                        COLORREF Right)
{
    const COLORREF Blue = RGB(0, 0, 255);
    const BOOL Full = (Flags & PW_RENDERFULLCONTENT) != 0 && IsWindowVisible(Window);
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 1000, 800);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    HBRUSH Brush = CreateSolidBrush(Blue);
    RECT All = {0, 0, 1000, 800};
    HRGN Region = CreateRectRgn(0, 0, 0, 0);
    XFORM World = {2, 0, 0, 2, 10, 20};
    POINT Points[3], Moved[3], Origin = {0, 0};
    COLORREF Pixel;

    if (!(Flags & PW_CLIENTONLY))
    {
        RECT Bounds;

        GetWindowRect(Window, &Bounds);
        ClientToScreen(Window, &Origin);
        Origin.x -= Bounds.left;
        Origin.y -= Bounds.top;
    }
    Points[0] = {Origin.x + 20, Origin.y + 20};
    Points[1] = {Origin.x + CLIENT_WIDTH - 20, Origin.y + CLIENT_HEIGHT - 20};
    Points[2] = {Origin.x + CLIENT_WIDTH + 30, Origin.y + CLIENT_HEIGHT + 30};
    FillRect(Memory, &All, Brush);
    if (Target->Change & TARGET_VIEWPORT)
        SetViewportOrgEx(Memory, 60, 50, NULL);
    if (Target->Change & TARGET_ORIGIN)
        SetWindowOrgEx(Memory, -50, -40, NULL);
    if (Target->Change & TARGET_SCALE)
    {
        SetMapMode(Memory, MM_ANISOTROPIC);
        SetWindowExtEx(Memory, 1, 1, NULL);
        SetViewportExtEx(Memory, 2, 2, NULL);
    }
    if (Target->Change & TARGET_MIRROR)
        SetLayout(Memory, LAYOUT_RTL);
    if (Target->Change & TARGET_WORLD)
    {
        SetGraphicsMode(Memory, GM_ADVANCED);
        SetWorldTransform(Memory, &World);
    }
    if (Target->Change & TARGET_CLIP)
        IntersectClipRect(Memory, 0, 0, Origin.x + CLIENT_WIDTH / 2, 800);
    CopyMemory(Moved, Points, sizeof(Moved));
    LPtoDP(Memory, Moved, ARRAYSIZE(Moved));
    ok(PrintWindow(Window, Memory, Flags), "%s, %s, flags %u: PrintWindow failed\n", Name, Target->Name, Flags);
    for (UINT Index = 0; Index < ARRAYSIZE(Points); ++Index)
    {
        POINT Point = Points[Index];

        LPtoDP(Memory, &Point, 1);
        ok(Point.x == Moved[Index].x && Point.y == Moved[Index].y, "%s, %s, flags %u: point %u moved to (%ld,%ld)\n",
           Name, Target->Name, Flags, Index, Point.x, Point.y);
    }
    ok((GetClipRgn(Memory, Region) == 1) == ((Target->Change & TARGET_CLIP) != 0),
       "%s, %s, flags %u: the clip region changed\n", Name, Target->Name, Flags);
    SelectObject(Memory, Old);
    DeleteDC(Memory);
    Memory = CreateCompatibleDC(Screen);
    Old = SelectObject(Memory, Bitmap);
    if (!Full)
    {
        CopyMemory(Points, Moved, sizeof(Points));
        if (Target->Change & TARGET_MIRROR)
        {
            Points[0] = Moved[1];
            Points[1] = Moved[0];
            Points[0].y = Moved[0].y;
            Points[1].y = Moved[1].y;
        }
    }
    Pixel = GetPixel(Memory, Points[0].x, Points[0].y);
    ok(Near(Pixel, Left), "%s, %s, flags %u: the left half is %06lx, expected %06lx\n", Name, Target->Name, Flags, Pixel,
       Left);
    if (!Full && (Target->Change & TARGET_CLIP))
        Right = Blue;
    Pixel = GetPixel(Memory, Points[1].x, Points[1].y);
    ok(Near(Pixel, Right), "%s, %s, flags %u: the right half is %06lx, expected %06lx\n", Name, Target->Name, Flags,
       Pixel, Right);
    Pixel = GetPixel(Memory, Points[2].x, Points[2].y);
    ok(Pixel == Blue, "%s, %s, flags %u: beside the window is %06lx\n", Name, Target->Name, Flags, Pixel);
    DeleteObject(Region);
    DeleteObject(Brush);
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}

static void CheckTargets(HWND Window, const char *Name, BOOL FullOnly, COLORREF Gdi, COLORREF Left, COLORREF Right)
{
    static const PRINT_TARGET Targets[] =
    {
        {"moved viewport", TARGET_VIEWPORT},
        {"moved window origin", TARGET_ORIGIN},
        {"scaled", TARGET_SCALE},
        {"scaled and moved", TARGET_SCALE | TARGET_VIEWPORT},
        {"mirrored", TARGET_MIRROR},
        {"world transform", TARGET_WORLD},
        {"clipped", TARGET_CLIP},
    };

    for (UINT Index = 0; Index < ARRAYSIZE(Targets); ++Index)
    {
        for (UINT Flags = FullOnly ? PW_RENDERFULLCONTENT : 0; Flags <= (PW_CLIENTONLY | PW_RENDERFULLCONTENT); ++Flags)
        {
            const BOOL Full = (Flags & PW_RENDERFULLCONTENT) != 0;

            CheckTarget(Window, Name, &Targets[Index], Flags, Full ? Left : Gdi, Full ? Right : RGB(255, 255, 255));
        }
    }
}

static LRESULT CALLBACK HalfProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_PAINT)
    {
        const RECT Half = {0, 0, CLIENT_WIDTH / 2, CLIENT_HEIGHT};
        HBRUSH Brush = CreateSolidBrush(RGB(0, 255, 0));
        PAINTSTRUCT Paint;

        FillRect(BeginPaint(Window, &Paint), &Half, Brush);
        EndPaint(Window, &Paint);
        DeleteObject(Brush);
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static void TestTargets(void)
{
    const COLORREF Green = RGB(0, 255, 0), White = RGB(255, 255, 255), Black = RGB(0, 0, 0);
    BOOL NoTransitions = TRUE;
    RECT Rect = {0, 0, CLIENT_WIDTH, CLIENT_HEIGHT};
    HWND Window;

    AdjustWindowRectEx(&Rect, WS_OVERLAPPEDWINDOW, FALSE, 0);
    Window = CreateWindowExW(WS_EX_TOPMOST, L"PrintHalf", L"Print targets", WS_OVERLAPPEDWINDOW, 100, 100,
                             Rect.right - Rect.left, Rect.bottom - Rect.top, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (Window == NULL)
        return;
    SetAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransitions, sizeof(NoTransitions));
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    Settle();
    CheckTargets(Window, "GDI", FALSE, Green, Green, White);
    ok(SetWindowDisplayAffinity(Window, WDA_MONITOR), "SetWindowDisplayAffinity failed: %lu\n", GetLastError());
    Settle();
    CheckTargets(Window, "protected", TRUE, Green, Black, Black);
    SetWindowDisplayAffinity(Window, WDA_NONE);
    ShowWindow(Window, SW_HIDE);
    Settle();
    CheckTargets(Window, "hidden", TRUE, Green, Black, Black);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    SetWindowLongW(Window, GWL_EXSTYLE, GetWindowLongW(Window, GWL_EXSTYLE) | WS_EX_LAYERED);
    ok(SetLayeredWindowAttributes(Window, 0, 255, LWA_ALPHA), "No layered window: %lu\n", GetLastError());
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_UPDATENOW);
    Settle();
    CheckTargets(Window, "layered", FALSE, Green, Green, White);
    DestroyWindow(Window);
    Settle();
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
        if (Case->Content == VisualBelow && Case->Half && Flags == 0)
            CheckTargets(Window, Case->Name, FALSE, RGB(255, 255, 255), RGB(0, 255, 0), RGB(255, 255, 255));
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

/* A print shows a control above the frame. The picture of a right to left window is mirrored */
static void TestControl(const char *Name, DWORD ExStyle, BOOL Flip)
{
    static UINT Pixels[CLIENT_WIDTH * CLIENT_HEIGHT];
    const COLORREF Gray = RGB(192, 192, 192);
    BOOL NoTransitions = TRUE;
    RECT Rect = {0, 0, CLIENT_WIDTH, CLIENT_HEIGHT}, Bounds, Area, Place;
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    IDXGISwapChain1 *Chain = NULL;
    HWND Window, Control;
    HDC Screen;

    AdjustWindowRectEx(&Rect, WS_OVERLAPPEDWINDOW, FALSE, ExStyle);
    Window = CreateWindowExW(WS_EX_TOPMOST | ExStyle, L"PrintHalf", L"Print control",
                             WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 100, 100, Rect.right - Rect.left,
                             Rect.bottom - Rect.top, NULL, NULL, GetModuleHandleW(NULL), NULL);
    Control = CreateWindowExW(0, L"PrintControl", L"", WS_CHILD | WS_VISIBLE, 40, 60, 80, 50, Window, NULL,
                              GetModuleHandleW(NULL), NULL);
    ok(Window != NULL && Control != NULL, "%s: no windows\n", Name);
    SetAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransitions, sizeof(NoTransitions));
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    Settle();
    if (Flip)
    {
        for (UINT Index = 0; Index < ARRAYSIZE(Pixels); ++Index)
            Pixels[Index] = Index % CLIENT_WIDTH < CLIENT_WIDTH / 2 ? 0xffff0000 : 0xff0000ff;
        Desc.Width = CLIENT_WIDTH;
        Desc.Height = CLIENT_HEIGHT;
        Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        Desc.SampleDesc.Count = 1;
        Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        Desc.BufferCount = 2;
        Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        ok(Factory->CreateSwapChainForHwnd(Device, Window, &Desc, NULL, NULL, &Chain) == S_OK, "%s: no chain\n", Name);
        for (int Frame = 0; Chain != NULL && Frame < 3; ++Frame)
        {
            ID3D11Texture2D *Buffer = NULL;

            ok(Chain->GetBuffer(0, IID_ID3D11Texture2D, (void **)&Buffer) == S_OK, "%s: no buffer\n", Name);
            Context->UpdateSubresource(Buffer, 0, NULL, Pixels, CLIENT_WIDTH * sizeof(UINT), 0);
            Buffer->Release();
            ok(Chain->Present(1, 0) == S_OK, "%s: Present failed\n", Name);
            Settle();
        }
    }
    GetWindowRect(Window, &Bounds);
    GetWindowRect(Control, &Place);
    GetClientRect(Window, &Area);
    MapWindowPoints(Window, NULL, (POINT *)&Area, 2);
    Screen = GetDC(NULL);
    ok(GetPixel(Screen, Place.left + 10, Place.top + 10) == Gray, "%s: the control is not on the screen\n", Name);
    for (UINT Flags = Flip ? PW_RENDERFULLCONTENT : 0; Flags <= (PW_CLIENTONLY | PW_RENDERFULLCONTENT); ++Flags)
    {
        const RECT *Source = (Flags & PW_CLIENTONLY) ? &Area : &Bounds;
        HDC Memory = CreateCompatibleDC(Screen);
        HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 500, 400);
        HGDIOBJ Old = SelectObject(Memory, Bitmap);

        ok(PrintWindow(Window, Memory, Flags), "%s, flags %u: PrintWindow failed\n", Name, Flags);
        for (LONG y = Area.top + 10; y < Area.bottom; y += 20)
        {
            for (LONG x = Area.left + 10; x < Area.right; x += 20)
            {
                const LONG Column = (ExStyle & WS_EX_LAYOUTRTL) ? Source->right - 1 - x : x - Source->left;
                const COLORREF Shown = GetPixel(Screen, x, y), Printed = GetPixel(Memory, Column, y - Source->top);

                ok(Printed == Shown, "%s, flags %u: %ld,%ld is %06lx, the screen shows %06lx\n", Name, Flags,
                   x - Area.left, y - Area.top, Printed, Shown);
            }
        }
        SelectObject(Memory, Old);
        DeleteObject(Bitmap);
        DeleteDC(Memory);
    }
    ReleaseDC(NULL, Screen);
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
    Class.lpfnWndProc = HalfProc;
    Class.lpszClassName = L"PrintHalf";
    RegisterClassW(&Class);
    Class.lpfnWndProc = DefWindowProcW;
    Class.hbrBackground = (HBRUSH)GetStockObject(LTGRAY_BRUSH);
    Class.lpszClassName = L"PrintControl";
    RegisterClassW(&Class);
    if (Factory != NULL)
    {
        for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
        {
            for (UINT Flags = 0; Flags <= (PW_CLIENTONLY | PW_RENDERFULLCONTENT); ++Flags)
                TestPrint(&Cases[Index], Flags);
        }
        TestTargets();
        TestControl("GDI", 0, FALSE);
        TestControl("GDI, right to left", WS_EX_LAYOUTRTL, FALSE);
        TestControl("control above a frame", 0, TRUE);
        TestControl("control above a frame, right to left", WS_EX_LAYOUTRTL, TRUE);
        Factory->Release();
    }
    UnregisterClassW(L"PrintContent", Class.hInstance);
    UnregisterClassW(L"PrintHalf", Class.hInstance);
    UnregisterClassW(L"PrintControl", Class.hInstance);
    Context->Release();
    Device->Release();
}
