/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a window and its child windows show their own Direct3D frames at the same time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>

#define LEFT 200
#define TOP 200
#define WIDTH 320
#define HEIGHT 240
#define CHILD_SIZE 80
#define SHOT_WIDTH 480
#define SHOT_HEIGHT HEIGHT
#define APART_X 360
#define MANY_CHILDREN 255
#define MORE_CHILDREN 520
#define LIMIT_CHILDREN 1100
#define LIMIT_COLUMNS 53
#define LIMIT_STEP 6
#define MANY_SIZE 8

typedef HRESULT (WINAPI *DWM_FLUSH)(void);

struct Shot
{
    COLORREF Pixels[SHOT_HEIGHT][SHOT_WIDTH];
};

static Shot Screen;
static const COLORREF Blue = RGB(0, 0, 255);
static const COLORREF Green = RGB(0, 255, 0);
static const COLORREF Red = RGB(255, 0, 0);
static const COLORREF Magenta = RGB(255, 0, 255);

struct Device
{
    ID3D11Device *Direct3D;
    ID3D11DeviceContext *Context;
    IDXGIFactory2 *Factory;
    IDXGIDevice2 *Queue;
    HANDLE Drawn;
};

struct Target
{
    HWND Window;
    IDXGISwapChain1 *Chain;
};

static BOOL CreateDevice(Device *Out)
{
    HMODULE Runtime = LoadLibraryW(L"d3d11.dll");
    PFN_D3D11_CREATE_DEVICE Create = Runtime ? reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(Runtime, "D3D11CreateDevice")) : NULL;
    IDXGIDevice *Dxgi = NULL;
    IDXGIAdapter *Adapter = NULL;

    ZeroMemory(Out, sizeof(*Out));
    if (!Create)
        return FALSE;
    if (FAILED(Create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &Out->Direct3D, NULL, &Out->Context)))
        Create(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &Out->Direct3D, NULL, &Out->Context);
    if (Out->Direct3D && SUCCEEDED(Out->Direct3D->QueryInterface(IID_PPV_ARGS(&Dxgi))) && SUCCEEDED(Dxgi->GetAdapter(&Adapter)))
        Adapter->GetParent(IID_PPV_ARGS(&Out->Factory));
    if (Dxgi)
        Dxgi->QueryInterface(IID_PPV_ARGS(&Out->Queue));
    Out->Drawn = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (Adapter)
        Adapter->Release();
    if (Dxgi)
        Dxgi->Release();
    return Out->Factory && Out->Queue && Out->Drawn;
}

static void DestroyDevice(Device *Source)
{
    if (Source->Drawn)
        CloseHandle(Source->Drawn);
    if (Source->Queue)
        Source->Queue->Release();
    if (Source->Factory)
        Source->Factory->Release();
    if (Source->Context)
        Source->Context->Release();
    if (Source->Direct3D)
        Source->Direct3D->Release();
}

static BOOL CreateChain(Device *Source, Target *Out, UINT Width, UINT Height, DXGI_SWAP_EFFECT Effect)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = { Width, Height, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, { 1, 0 }, DXGI_USAGE_RENDER_TARGET_OUTPUT,
                                   Effect == DXGI_SWAP_EFFECT_DISCARD ? 1u : 2u, DXGI_SCALING_STRETCH, Effect,
                                   DXGI_ALPHA_MODE_UNSPECIFIED, 0 };
    HRESULT Hr = Source->Factory->CreateSwapChainForHwnd(Source->Direct3D, Out->Window, &Desc, NULL, NULL, &Out->Chain);

    ok(Hr == S_OK, "CreateSwapChainForHwnd returned %#lx\n", Hr);
    return Hr == S_OK;
}

static HWND CreateTestWindow(HWND Parent, int X, int Y, UINT Width, UINT Height)
{
    HWND Window = CreateWindowExW(Parent ? 0 : WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"static", L"child_frames",
                                  (Parent ? WS_CHILD | WS_CLIPSIBLINGS : WS_POPUP) | WS_CLIPCHILDREN | WS_VISIBLE,
                                  X, Y, Width, Height, Parent, NULL, NULL, NULL);

    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    return Window;
}

static BOOL CreateTarget(Device *Source, Target *Out, HWND Parent, int X, int Y, UINT Width, UINT Height, DXGI_SWAP_EFFECT Effect)
{
    Out->Chain = NULL;
    Out->Window = CreateTestWindow(Parent, X, Y, Width, Height);
    return Out->Window && CreateChain(Source, Out, Width, Height, Effect);
}

static void DestroyTarget(Device *Source, Target *Old)
{
    if (Old->Chain)
        Old->Chain->Release();
    Source->Context->Flush();
    if (Old->Window)
        DestroyWindow(Old->Window);
    ZeroMemory(Old, sizeof(*Old));
}

static void DispatchPending(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

/* A blit frame shares its surface with GDI, so a paint that is still pending would erase it */
static HRESULT Present(Device *Source, Target *Shown, COLORREF Color)
{
    const float Values[4] = { GetRValue(Color) / 255.0f, GetGValue(Color) / 255.0f, GetBValue(Color) / 255.0f, 1.0f };
    ID3D11RenderTargetView *View = NULL;
    ID3D11Texture2D *Buffer = NULL;
    HRESULT Hr;

    DispatchPending();
    Hr = Shown->Chain->GetBuffer(0, IID_PPV_ARGS(&Buffer));
    if (SUCCEEDED(Hr))
        Hr = Source->Direct3D->CreateRenderTargetView(Buffer, NULL, &View);
    if (SUCCEEDED(Hr))
    {
        Source->Context->ClearRenderTargetView(View, Values);
        Hr = Shown->Chain->Present(0, 0);
    }
    if (View)
        View->Release();
    if (Buffer)
        Buffer->Release();
    return Hr;
}

#define ok_present(Shown, Color) \
    do \
    { \
        HRESULT Result = Present(Source, Shown, Color); \
        ok(Result == S_OK, "Present returned %#lx\n", Result); \
    } while (0)

static void WaitDrawn(Device *Source)
{
    HRESULT Hr = Source->Queue->EnqueueSetEvent(Source->Drawn);

    ok(Hr == S_OK, "EnqueueSetEvent returned %#lx\n", Hr);
    if (Hr == S_OK)
    {
        const DWORD Wait = WaitForSingleObject(Source->Drawn, INFINITE);

        ok(Wait == WAIT_OBJECT_0, "The wait for the drawing returned %#lx, error %lu\n", Wait, GetLastError());
    }
}

/* The first flush can end with a frame that was started before the change */
static void Capture(Device *Source, DWM_FLUSH Flush)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), SHOT_WIDTH, -SHOT_HEIGHT, 1, 32, BI_RGB } };
    HDC Desktop = GetDC(NULL), Memory = CreateCompatibleDC(Desktop);
    void *Bits = NULL;
    HBITMAP Bitmap = CreateDIBSection(Desktop, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    HRESULT Hr;

    DispatchPending();
    WaitDrawn(Source);
    for (UINT Frame = 0; Frame < 2; ++Frame)
    {
        Hr = Flush();
        ok(Hr == S_OK, "DwmFlush returned %#lx\n", Hr);
    }
    FillMemory(&Screen, sizeof(Screen), 0xFF);
    if (Bits && BitBlt(Memory, 0, 0, SHOT_WIDTH, SHOT_HEIGHT, Desktop, LEFT, TOP, SRCCOPY))
    {
        GdiFlush();
        for (UINT Y = 0; Y < SHOT_HEIGHT; ++Y)
        {
            for (UINT X = 0; X < SHOT_WIDTH; ++X)
            {
                const DWORD Value = static_cast<const DWORD *>(Bits)[Y * SHOT_WIDTH + X];
                Screen.Pixels[Y][X] = RGB((Value >> 16) & 0xFF, (Value >> 8) & 0xFF, Value & 0xFF);
            }
        }
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Desktop);
}

#define ok_pixel(Step, X, Y, Expected) \
    ok(Screen.Pixels[Y][X] == (Expected), "effects %d and %d, %s: (%d,%d) is %06lx, expected %06lx\n", \
       ParentEffect, ChildEffect, Step, X, Y, Screen.Pixels[Y][X], (COLORREF)(Expected))

static void MoveTo(HWND Window, BOOL Raise, int X, int Y)
{
    BOOL Ret = SetWindowPos(Window, HWND_TOP, X, Y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | (Raise ? 0 : SWP_NOZORDER));

    ok(Ret, "SetWindowPos failed, error %lu\n", GetLastError());
}

static void TestFrames(Device *Source, DWM_FLUSH Flush, DXGI_SWAP_EFFECT ParentEffect, DXGI_SWAP_EFFECT ChildEffect)
{
    Target Parent = {}, First = {}, Second = {};

    if (!CreateTarget(Source, &Parent, NULL, LEFT, TOP, WIDTH, HEIGHT, ParentEffect) ||
        !CreateTarget(Source, &First, Parent.Window, 20, 20, CHILD_SIZE, CHILD_SIZE, ChildEffect) ||
        !CreateTarget(Source, &Second, Parent.Window, 200, 20, CHILD_SIZE, CHILD_SIZE, ChildEffect))
        goto Done;

    ok_present(&Parent, Blue);
    Capture(Source, Flush);
    ok_pixel("parent presented", 150, 200, Blue);
    ok_present(&First, Green);
    Capture(Source, Flush);
    ok_pixel("child presented", 60, 60, Green);
    ok_pixel("child presented", 150, 200, Blue);
    ok_present(&Second, Red);
    Capture(Source, Flush);
    ok_pixel("second child presented", 240, 60, Red);
    ok_pixel("second child presented", 60, 60, Green);
    ok_pixel("second child presented", 150, 200, Blue);

    ok_present(&Parent, Magenta);
    Capture(Source, Flush);
    ok_pixel("parent presented again", 150, 200, Magenta);
    ok_pixel("parent presented again", 60, 60, Green);
    ok_pixel("parent presented again", 240, 60, Red);

    MoveTo(First.Window, FALSE, 20, 140);
    ok_present(&Parent, Blue);
    ok_present(&First, Green);
    Capture(Source, Flush);
    ok_pixel("child moved", 60, 180, Green);
    ok_pixel("child moved", 60, 60, Blue);
    ok_pixel("child moved", 240, 60, Red);

    ShowWindow(First.Window, SW_HIDE);
    ok_present(&Parent, Magenta);
    Capture(Source, Flush);
    ok_pixel("child hidden", 60, 180, Magenta);
    ok_pixel("child hidden", 240, 60, Red);
    ok_present(&First, Green);
    Capture(Source, Flush);
    ok_pixel("hidden child presented", 60, 180, Magenta);

    DestroyTarget(Source, &Second);
    ok_present(&Parent, Blue);
    Capture(Source, Flush);
    ok_pixel("second child destroyed", 240, 60, Blue);

Done:
    DestroyTarget(Source, &Second);
    DestroyTarget(Source, &First);
    DestroyTarget(Source, &Parent);
}

/* Only a flip frame of the parent is still there below a child that goes away: no frame is presented after each change */
static void TestTransitions(Device *Source, DWM_FLUSH Flush)
{
    const DXGI_SWAP_EFFECT ParentEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, ChildEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    Target Parent = {}, First = {}, Second = {};

    if (!CreateTarget(Source, &Parent, NULL, LEFT, TOP, WIDTH, HEIGHT, ParentEffect) ||
        !CreateTarget(Source, &First, Parent.Window, 20, 20, CHILD_SIZE, CHILD_SIZE, ChildEffect) ||
        !CreateTarget(Source, &Second, Parent.Window, 200, 20, CHILD_SIZE, CHILD_SIZE, ChildEffect))
        goto Done;
    ok_present(&Parent, Blue);
    ok_present(&First, Green);
    ok_present(&Second, Red);
    Capture(Source, Flush);
    ok_pixel("all presented", 150, 200, Blue);
    ok_pixel("all presented", 60, 60, Green);
    ok_pixel("all presented", 240, 60, Red);

    MoveTo(First.Window, FALSE, 20, 140);
    Capture(Source, Flush);
    ok_pixel("only moved", 60, 60, Blue);
    ok_pixel("only moved", 60, 180, Green);
    ok_pixel("only moved", 240, 60, Red);

    MoveTo(First.Window, TRUE, 160, 60);
    Capture(Source, Flush);
    ok_pixel("moved over the sibling", 60, 180, Blue);
    ok_pixel("moved over the sibling", 180, 120, Green);
    ok_pixel("moved over the sibling", 220, 80, Green);
    ok_pixel("moved over the sibling", 260, 40, Red);

    MoveTo(Second.Window, TRUE, 200, 20);
    Capture(Source, Flush);
    ok_pixel("sibling raised", 220, 80, Red);
    ok_pixel("sibling raised", 180, 120, Green);

    ShowWindow(Second.Window, SW_HIDE);
    Capture(Source, Flush);
    ok_pixel("sibling hidden", 220, 80, Green);
    ok_pixel("sibling hidden", 260, 40, Blue);

    ShowWindow(Second.Window, SW_SHOWNA);
    Capture(Source, Flush);
    ok_pixel("sibling shown", 220, 80, Red);
    ok_pixel("sibling shown", 260, 40, Red);

    DestroyTarget(Source, &Second);
    Capture(Source, Flush);
    ok_pixel("sibling destroyed", 220, 80, Green);
    ok_pixel("sibling destroyed", 260, 40, Blue);
    ok_pixel("sibling destroyed", 20, 20, Blue);

Done:
    DestroyTarget(Source, &Second);
    DestroyTarget(Source, &First);
    DestroyTarget(Source, &Parent);
}

static void TestNested(Device *Source, DWM_FLUSH Flush)
{
    const DXGI_SWAP_EFFECT ParentEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, ChildEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    Target Parent = {}, Inner = {};
    HWND Middle = NULL;

    if (!CreateTarget(Source, &Parent, NULL, LEFT, TOP, WIDTH, HEIGHT, ParentEffect) ||
        !(Middle = CreateTestWindow(Parent.Window, 20, 20, CHILD_SIZE, CHILD_SIZE)) ||
        !CreateTarget(Source, &Inner, Middle, 40, 40, CHILD_SIZE, CHILD_SIZE, ChildEffect))
        goto Done;
    ok_present(&Parent, Blue);
    ok_present(&Inner, Green);
    Capture(Source, Flush);
    ok_pixel("nested", 80, 80, Green);
    ok_pixel("nested", 98, 98, Green);
    ok_pixel("nested", 102, 80, Blue);
    ok_pixel("nested", 80, 102, Blue);

    MoveTo(Middle, FALSE, 200, 120);
    Capture(Source, Flush);
    ok_pixel("nested parent moved", 80, 80, Blue);
    ok_pixel("nested parent moved", 260, 180, Green);
    ok_pixel("nested parent moved", 282, 180, Blue);

    ShowWindow(Middle, SW_HIDE);
    Capture(Source, Flush);
    ok_pixel("nested parent hidden", 260, 180, Blue);

Done:
    DestroyTarget(Source, &Inner);
    if (Middle)
        DestroyWindow(Middle);
    DestroyTarget(Source, &Parent);
}

static void Paint(HWND Window, COLORREF Color)
{
    HBRUSH Brush = CreateSolidBrush(Color);
    HDC Dc = GetDC(Window);
    RECT Client;

    DispatchPending();
    GetClientRect(Window, &Client);
    FillRect(Dc, &Client, Brush);
    ReleaseDC(Window, Dc);
    GdiFlush();
    DeleteObject(Brush);
}

static void PresentAll(Device *Source, Target *Children, UINT Count, COLORREF Color, const char *Step)
{
    HRESULT First = S_OK;
    UINT Failed = 0, At = 0;

    for (UINT Index = 0; Index < Count; ++Index)
    {
        const HRESULT Hr = Present(Source, &Children[Index], Color);

        if (Hr != S_OK && Failed++ == 0)
        {
            First = Hr;
            At = Index;
        }
    }
    ok(Failed == 0, "%s: %u of %u presents failed, the first one for child %u with %#lx\n", Step, Failed, Count, At, First);
}

/* Other top-level windows stay on the screen, and every present succeeds, however many child windows present */
static void TestMany(Device *Source, DWM_FLUSH Flush)
{
    const DXGI_SWAP_EFFECT ParentEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, ChildEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    static Target Children[MORE_CHILDREN];
    HWND Apart = NULL, Late = NULL;
    Target Parent = {};
    UINT Count = 0, Shown = 0;

    if (!CreateTarget(Source, &Parent, NULL, LEFT, TOP, WIDTH, HEIGHT, ParentEffect) ||
        !(Apart = CreateTestWindow(NULL, LEFT + APART_X, TOP, CHILD_SIZE, CHILD_SIZE)))
        goto Done;
    ok_present(&Parent, Blue);
    Paint(Apart, Green);
    Capture(Source, Flush);
    ok_pixel("no children", 300, 230, Blue);
    ok_pixel("no children", APART_X + 40, 40, Green);

    for (; Count < MANY_CHILDREN; ++Count)
    {
        if (!CreateTarget(Source, &Children[Count], Parent.Window, Count % 32 * 10, Count / 32 * 10, MANY_SIZE, MANY_SIZE, ChildEffect))
            goto Done;
    }
    PresentAll(Source, Children, Count, Red, "many children");
    Paint(Apart, Magenta);
    Capture(Source, Flush);
    ok_pixel("many children", 300, 230, Blue);
    ok_pixel("many children", APART_X + 40, 40, Magenta);

    for (; Count < MORE_CHILDREN; ++Count)
    {
        if (!CreateTarget(Source, &Children[Count], Parent.Window, Count % 32 * 10, Count / 32 * 10, MANY_SIZE, MANY_SIZE, ChildEffect))
            goto Done;
    }
    PresentAll(Source, &Children[MANY_CHILDREN], MORE_CHILDREN - MANY_CHILDREN, Red, "more children");
    Late = CreateTestWindow(NULL, LEFT + APART_X, TOP + 120, CHILD_SIZE, CHILD_SIZE);
    if (!Late)
        goto Done;
    Paint(Apart, Green);
    Paint(Late, Red);
    Capture(Source, Flush);
    ok_pixel("more children", 300, 230, Blue);
    ok_pixel("more children", APART_X + 40, 40, Green);
    ok_pixel("more children", APART_X + 40, 160, Red);
    ok_pixel("more children", 4, 4, Red);
    ok_pixel("more children", 4, 74, Red);

    PresentAll(Source, Children, Count, Green, "presented again");
    ok_present(&Parent, Magenta);
    Paint(Apart, Red);
    Paint(Late, Blue);
    Capture(Source, Flush);
    ok_pixel("presented again", 300, 230, Magenta);
    ok_pixel("presented again", APART_X + 40, 40, Red);
    ok_pixel("presented again", APART_X + 40, 160, Blue);
    ok_pixel("presented again", 4, 4, Green);
    ok_pixel("presented again", 4, 74, Green);
    while (Shown < Count && Screen.Pixels[Shown / 32 * 10 + 4][Shown % 32 * 10 + 4] == Green)
        ++Shown;
    ok(Shown == Count, "%u of %u children show their new frame\n", Shown, Count);

Done:
    for (UINT Index = 0; Index < ARRAYSIZE(Children); ++Index)
    {
        if (Children[Index].Window)
            DestroyTarget(Source, &Children[Index]);
    }
    if (Late)
        DestroyWindow(Late);
    if (Apart)
        DestroyWindow(Apart);
    DestroyTarget(Source, &Parent);
}

/* A topmost target is above the child windows, the other kind is below them */
static void TestCompositionTarget(Device *Source, DWM_FLUSH Flush, BOOL Topmost)
{
    typedef HRESULT (WINAPI *CREATE_COMPOSITION)(IDXGIDevice *, REFIID, void **);
    const DXGI_SWAP_EFFECT ParentEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, ChildEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    DXGI_SWAP_CHAIN_DESC1 Desc = { CHILD_SIZE, CHILD_SIZE, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, { 1, 0 },
                                   DXGI_USAGE_RENDER_TARGET_OUTPUT, 2, DXGI_SCALING_STRETCH, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL,
                                   DXGI_ALPHA_MODE_IGNORE, 0 };
    CREATE_COMPOSITION Create = reinterpret_cast<CREATE_COMPOSITION>(GetProcAddress(LoadLibraryW(L"dcomp.dll"), "DCompositionCreateDevice"));
    Target Parent = {}, Child = {}, Composed = {};
    IDCompositionDevice *Composition = NULL;
    IDCompositionTarget *Root = NULL;
    IDCompositionVisual *Visual = NULL;
    HRESULT Hr;

    ok(Create != NULL, "DCompositionCreateDevice was not found\n");
    if (!Create || !CreateTarget(Source, &Parent, NULL, LEFT, TOP, WIDTH, HEIGHT, ParentEffect) ||
        !CreateTarget(Source, &Child, Parent.Window, 20, 20, CHILD_SIZE, CHILD_SIZE, ChildEffect))
        goto Done;
    Hr = Source->Factory->CreateSwapChainForComposition(Source->Direct3D, &Desc, NULL, &Composed.Chain);
    ok(Hr == S_OK, "CreateSwapChainForComposition returned %#lx\n", Hr);
    if (SUCCEEDED(Hr))
        Hr = Create(Source->Queue, IID_PPV_ARGS(&Composition));
    if (SUCCEEDED(Hr))
        Hr = Composition->CreateTargetForHwnd(Parent.Window, Topmost, &Root);
    if (SUCCEEDED(Hr))
        Hr = Composition->CreateVisual(&Visual);
    if (SUCCEEDED(Hr))
        Hr = Visual->SetContent(Composed.Chain);
    if (SUCCEEDED(Hr))
        Hr = Visual->SetOffsetX(60.0f);
    if (SUCCEEDED(Hr))
        Hr = Visual->SetOffsetY(60.0f);
    if (SUCCEEDED(Hr))
        Hr = Root->SetRoot(Visual);
    ok(Hr == S_OK, "The visual tree returned %#lx\n", Hr);
    if (FAILED(Hr))
        goto Done;
    ok_present(&Parent, Blue);
    ok_present(&Child, Green);
    ok_present(&Composed, Red);
    Hr = Composition->Commit();
    ok(Hr == S_OK, "Commit returned %#lx\n", Hr);
    Hr = Composition->WaitForCommitCompletion();
    ok(Hr == S_OK, "WaitForCommitCompletion returned %#lx\n", Hr);
    Capture(Source, Flush);
    ok_pixel(Topmost ? "topmost target" : "lower target", 40, 40, Green);
    ok_pixel(Topmost ? "topmost target" : "lower target", 80, 80, Topmost ? Red : Green);
    ok_pixel(Topmost ? "topmost target" : "lower target", 120, 120, Red);
    ok_pixel(Topmost ? "topmost target" : "lower target", 300, 200, Blue);

Done:
    if (Visual)
        Visual->Release();
    if (Root)
        Root->Release();
    if (Composition)
        Composition->Release();
    DestroyTarget(Source, &Composed);
    DestroyTarget(Source, &Child);
    DestroyTarget(Source, &Parent);
}

/* The frame stays with a window that gets another parent: nothing is presented after each change */
static void TestDetach(Device *Source, DWM_FLUSH Flush)
{
    const DXGI_SWAP_EFFECT ParentEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, ChildEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    Target Parent = {}, Child = {}, Other = {};
    HWND Old;

    if (!CreateTarget(Source, &Parent, NULL, LEFT, TOP, WIDTH, HEIGHT, ParentEffect) ||
        !CreateTarget(Source, &Child, Parent.Window, 20, 20, CHILD_SIZE, CHILD_SIZE, ChildEffect))
        goto Done;
    ok_present(&Parent, Blue);
    ok_present(&Child, Green);
    Capture(Source, Flush);
    ok_pixel("before SetParent", 60, 60, Green);

    Old = SetParent(Child.Window, NULL);
    ok(Old == Parent.Window, "SetParent returned %p, error %lu\n", Old, GetLastError());
    SetWindowPos(Child.Window, HWND_TOPMOST, LEFT + APART_X, TOP, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    Capture(Source, Flush);
    ok_pixel("after SetParent", APART_X + 40, 40, Green);
    ok_pixel("after SetParent", 60, 60, Blue);

    Old = SetParent(Child.Window, Parent.Window);
    ok(Old != Parent.Window, "SetParent returned the new parent\n");
    SetWindowPos(Child.Window, HWND_TOP, 200, 100, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    Capture(Source, Flush);
    ok_pixel("child again", 240, 140, Green);
    ok_pixel("child again", 60, 60, Blue);

    if (!CreateTarget(Source, &Other, NULL, LEFT + APART_X, TOP, CHILD_SIZE, HEIGHT, ParentEffect))
        goto Done;
    ok_present(&Other, Red);
    Old = SetParent(Child.Window, Other.Window);
    ok(Old == Parent.Window, "SetParent returned %p, error %lu\n", Old, GetLastError());
    SetWindowPos(Child.Window, HWND_TOP, 0, 100, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    Capture(Source, Flush);
    ok_pixel("another parent", APART_X + 40, 140, Green);
    ok_pixel("another parent", APART_X + 40, 40, Red);
    ok_pixel("another parent", 240, 140, Blue);

    ok_present(&Child, Magenta);
    Capture(Source, Flush);
    ok_pixel("presented again", APART_X + 40, 140, Magenta);

Done:
    DestroyTarget(Source, &Child);
    DestroyTarget(Source, &Other);
    DestroyTarget(Source, &Parent);
}

/* The children of one window do not take the place of the only child of another window */
static void TestOtherWindow(Device *Source, DWM_FLUSH Flush)
{
    const DXGI_SWAP_EFFECT ParentEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, ChildEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    static Target Children[MANY_CHILDREN + 1];
    Target Parent = {}, Apart = {}, Child = {};
    UINT Count = 0;

    if (!CreateTarget(Source, &Parent, NULL, LEFT, TOP, WIDTH, HEIGHT, ParentEffect) ||
        !CreateTarget(Source, &Apart, NULL, LEFT + APART_X, TOP, CHILD_SIZE, CHILD_SIZE, ParentEffect) ||
        !CreateTarget(Source, &Child, Apart.Window, 20, 20, 40, 40, ChildEffect))
        goto Done;
    ok_present(&Parent, Blue);
    ok_present(&Apart, Magenta);
    for (; Count < ARRAYSIZE(Children); ++Count)
    {
        if (!CreateTarget(Source, &Children[Count], Parent.Window, Count % 32 * 10, Count / 32 * 10, MANY_SIZE, MANY_SIZE, ChildEffect))
            goto Done;
    }
    PresentAll(Source, Children, Count, Red, "children of the other window");
    ok_present(&Child, Green);
    Capture(Source, Flush);
    ok_pixel("other window", 4, 4, Red);
    ok_pixel("other window", APART_X + 40, 40, Green);
    ok_pixel("other window", APART_X + 10, 10, Magenta);

Done:
    for (UINT Index = 0; Index < ARRAYSIZE(Children); ++Index)
    {
        if (Children[Index].Window)
            DestroyTarget(Source, &Children[Index]);
    }
    DestroyTarget(Source, &Child);
    DestroyTarget(Source, &Apart);
    DestroyTarget(Source, &Parent);
}

/* However many children there are, one whose present succeeds is shown, and another window still gets its child */
static void TestLimit(Device *Source, DWM_FLUSH Flush)
{
    const DXGI_SWAP_EFFECT ParentEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, ChildEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    static Target Children[LIMIT_CHILDREN];
    static BOOL Presented[LIMIT_CHILDREN];
    Target Parent = {}, Apart = {}, Child = {};
    UINT Count = 0, Succeeded = 0, Wrong = 0;

    if (!CreateTarget(Source, &Parent, NULL, LEFT, TOP, WIDTH, HEIGHT, ParentEffect) ||
        !CreateTarget(Source, &Apart, NULL, LEFT + APART_X, TOP, CHILD_SIZE, CHILD_SIZE, ParentEffect) ||
        !CreateTarget(Source, &Child, Apart.Window, 20, 20, 40, 40, ChildEffect))
        goto Done;
    ok_present(&Parent, Blue);
    ok_present(&Apart, Magenta);
    for (; Count < LIMIT_CHILDREN; ++Count)
    {
        if (!CreateTarget(Source, &Children[Count], Parent.Window, Count % LIMIT_COLUMNS * LIMIT_STEP,
                          Count / LIMIT_COLUMNS * LIMIT_STEP, LIMIT_STEP, LIMIT_STEP, ChildEffect))
            goto Done;
        Presented[Count] = Present(Source, &Children[Count], Red) == S_OK;
        Succeeded += Presented[Count];
    }
    ok_present(&Child, Green);
    Capture(Source, Flush);
    for (UINT Index = 0; Index < Count; ++Index)
    {
        const COLORREF Pixel = Screen.Pixels[Index / LIMIT_COLUMNS * LIMIT_STEP + 3][Index % LIMIT_COLUMNS * LIMIT_STEP + 3];

        if ((Pixel == Red) != Presented[Index])
            ++Wrong;
    }
    ok(Succeeded > MORE_CHILDREN, "Only %u of %u presents succeeded\n", Succeeded, Count);
    ok(Wrong == 0, "%u of %u children do not match the result of their present\n", Wrong, Count);
    ok_pixel("limit", 319, 239, Blue);
    ok_pixel("limit", APART_X + 40, 40, Green);
    ok_pixel("limit", APART_X + 10, 10, Magenta);

Done:
    for (UINT Index = 0; Index < ARRAYSIZE(Children); ++Index)
    {
        if (Children[Index].Window)
            DestroyTarget(Source, &Children[Index]);
    }
    DestroyTarget(Source, &Child);
    DestroyTarget(Source, &Apart);
    DestroyTarget(Source, &Parent);
}

static int RunPresenter(char **Argv)
{
    HANDLE Ready = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(_strtoui64(Argv[4], NULL, 16)));
    HANDLE Done = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(_strtoui64(Argv[5], NULL, 16)));
    Target Shown = { reinterpret_cast<HWND>(static_cast<ULONG_PTR>(_strtoui64(Argv[3], NULL, 16))), NULL };
    Device Source;

    if (!CreateDevice(&Source) || !CreateChain(&Source, &Shown, CHILD_SIZE, CHILD_SIZE, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL) ||
        Present(&Source, &Shown, Green) != S_OK)
        return 2;
    WaitDrawn(&Source);
    if (!SetEvent(Ready) || WaitForSingleObject(Done, INFINITE) != WAIT_OBJECT_0)
        return 2;
    TerminateProcess(GetCurrentProcess(), 0);
    return 3;
}

static DWORD WaitDispatching(DWORD Count, const HANDLE *Objects)
{
    DWORD Wait;

    while ((Wait = MsgWaitForMultipleObjects(Count, Objects, FALSE, INFINITE, QS_ALLINPUT)) == WAIT_OBJECT_0 + Count)
        DispatchPending();
    ok(Wait != WAIT_FAILED, "MsgWaitForMultipleObjects failed, error %lu\n", GetLastError());
    return Wait;
}

/* The window of the ended presenter is not checked: Windows 11 keeps the last frame there and refuses a new swap chain */
static void TestPresenterEnds(Device *Source, DWM_FLUSH Flush)
{
    const DXGI_SWAP_EFFECT ParentEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, ChildEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    HANDLE Ready = CreateEventW(&Inherit, TRUE, FALSE, NULL), Finish = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    Target Parent = {}, First = {}, Second = {};
    PROCESS_INFORMATION Info = {};
    STARTUPINFOA Startup = {};
    char Command[MAX_PATH + 96];
    HANDLE Objects[2];
    DWORD Wait, Code = ~0u;
    char **Argv;
    BOOL Ret;

    ok(Ready && Finish, "CreateEventW failed, error %lu\n", GetLastError());
    if (!Ready || !Finish)
        goto Done;
    if (!CreateTarget(Source, &Parent, NULL, LEFT, TOP, WIDTH, HEIGHT, ParentEffect) ||
        !(First.Window = CreateTestWindow(Parent.Window, 20, 20, CHILD_SIZE, CHILD_SIZE)) ||
        !CreateTarget(Source, &Second, Parent.Window, 200, 20, CHILD_SIZE, CHILD_SIZE, ChildEffect))
        goto Done;
    ok_present(&Parent, Blue);
    ok_present(&Second, Red);

    winetest_get_mainargs(&Argv);
    snprintf(Command, sizeof(Command), "\"%s\" child_frames presenter %Ix %Ix %Ix", Argv[0], reinterpret_cast<ULONG_PTR>(First.Window),
             reinterpret_cast<ULONG_PTR>(Ready), reinterpret_cast<ULONG_PTR>(Finish));
    Startup.cb = sizeof(Startup);
    Ret = CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Info);
    ok(Ret, "CreateProcess failed, error %lu\n", GetLastError());
    if (!Ret)
        goto Done;
    Objects[0] = Ready;
    Objects[1] = Info.hProcess;
    Wait = WaitDispatching(2, Objects);
    ok(Wait == WAIT_OBJECT_0, "The presenter is not ready, the wait returned %#lx\n", Wait);
    Capture(Source, Flush);
    ok_pixel("other process presented", 60, 60, Green);
    ok_pixel("other process presented", 240, 60, Red);
    ok_pixel("other process presented", 150, 200, Blue);

    Ret = SetEvent(Finish);
    ok(Ret, "SetEvent failed, error %lu\n", GetLastError());
    if (!Ret || WaitDispatching(1, &Info.hProcess) != WAIT_OBJECT_0)
        TerminateProcess(Info.hProcess, 3);
    GetExitCodeProcess(Info.hProcess, &Code);
    ok(Code == 0, "The presenter returned %lu\n", Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    Capture(Source, Flush);
    ok_pixel("other process ended", 240, 60, Red);
    ok_pixel("other process ended", 150, 200, Blue);

Done:
    DestroyTarget(Source, &Second);
    DestroyTarget(Source, &First);
    DestroyTarget(Source, &Parent);
    if (Ready)
        CloseHandle(Ready);
    if (Finish)
        CloseHandle(Finish);
}

START_TEST(child_frames)
{
    HMODULE Dwm = LoadLibraryW(L"dwmapi.dll");
    DWM_FLUSH Flush = Dwm ? reinterpret_cast<DWM_FLUSH>(GetProcAddress(Dwm, "DwmFlush")) : NULL;
    Device Source;
    char **Argv;

    if (winetest_get_mainargs(&Argv) > 5 && !strcmp(Argv[2], "presenter"))
        ExitProcess(RunPresenter(Argv));
    if (!Flush || FAILED(Flush()))
    {
        skip("Desktop composition is off\n");
        return;
    }
    if (CreateDevice(&Source))
    {
        TestFrames(&Source, Flush, DXGI_SWAP_EFFECT_DISCARD, DXGI_SWAP_EFFECT_DISCARD);
        TestFrames(&Source, Flush, DXGI_SWAP_EFFECT_DISCARD, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL);
        TestFrames(&Source, Flush, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL);
        TestTransitions(&Source, Flush);
        TestNested(&Source, Flush);
        TestPresenterEnds(&Source, Flush);
        TestCompositionTarget(&Source, Flush, FALSE);
        TestCompositionTarget(&Source, Flush, TRUE);
        TestDetach(&Source, Flush);
        TestOtherWindow(&Source, Flush);
        TestMany(&Source, Flush);
        TestLimit(&Source, Flush);
    }
    else
    {
        skip("No Direct3D 11 device\n");
    }
    DestroyDevice(&Source);
}
