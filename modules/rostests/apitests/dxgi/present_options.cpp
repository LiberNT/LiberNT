/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the rotation, color space, scaling and dirty rectangles of window swap chains
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define WIDL_EXPLICIT_AGGREGATE_RETURNS
#include <apitest.h>
#include <initguid.h>
#include <d3d11_1.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <dwmapi.h>

#define LEFT 100
#define TOP 100
#define WIDTH 200
#define HEIGHT 100
#define WAIT_LIMIT 60000

typedef HRESULT (WINAPI *FLUSH)(void);
typedef HRESULT (WINAPI *SET_ATTRIBUTE)(HWND, DWORD, const void *, DWORD);

static FLUSH Flush;
static SET_ATTRIBUTE SetAttribute;
static BOOL Build9974;
static BOOL InChild;

/* Draws with D3D11 or D3D12 */
struct RENDERER
{
    const char *Name;
    IDXGIFactory2 *Factory;
    ID3D11Device *Device11;
    ID3D11DeviceContext *Context;
    ID3D11DeviceContext1 *Context1;
    ID3D11Query *Query;
    ID3D12Device *Device12;
    ID3D12CommandQueue *Queue;
    ID3D12CommandAllocator *Allocator;
    ID3D12GraphicsCommandList *List;
    ID3D12DescriptorHeap *Heap;
    ID3D12Fence *Fence;
    HANDLE Event;
    UINT64 Value;
};

static const float Red[4] = { 1, 0, 0, 1 }, Green[4] = { 0, 1, 0, 1 }, Blue[4] = { 0, 0, 1, 1 };
static const float Yellow[4] = { 1, 1, 0, 1 }, Magenta[4] = { 1, 0, 1, 1 };

extern "C++" template<typename T> static void Drop(T *&Object)
{
    if (Object)
        Object->Release();
    Object = NULL;
}

/* The tables hold what Windows 11 26200.6584 shows. One run on a modified 26200.9974 showed a few other pictures. */
static BOOL IsBuild9974(void)
{
    static const WCHAR Key[] = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    WCHAR Build[16];
    DWORD Revision, Size = sizeof(Build);

    if (RegGetValueW(HKEY_LOCAL_MACHINE, Key, L"CurrentBuild", RRF_RT_REG_SZ, NULL, Build, &Size) != ERROR_SUCCESS)
        return FALSE;
    Size = sizeof(Revision);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, Key, L"UBR", RRF_RT_REG_DWORD, NULL, &Revision, &Size) != ERROR_SUCCESS)
        return FALSE;
    return !wcscmp(Build, L"26200") && Revision == 9974;
}

static BOOL Finish(RENDERER *R)
{
    if (R->Device11)
    {
        BOOL Done = FALSE;

        R->Context->End(R->Query);
        while (R->Context->GetData(R->Query, &Done, sizeof(Done), 0) == S_FALSE)
            SwitchToThread();
        return Done;
    }
    if (R->Queue->Signal(R->Fence, ++R->Value) != S_OK || R->Fence->SetEventOnCompletion(R->Value, R->Event) != S_OK)
        return FALSE;
    return WaitForSingleObject(R->Event, WAIT_LIMIT) == WAIT_OBJECT_0;
}

static void Settle(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    for (int Index = 0; Index < 3; ++Index)
        Flush();
}

static HWND MakeWindow(int Width, int Height)
{
    HWND Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"PresentOptions", L"", WS_POPUP, LEFT, TOP, Width, Height,
                                  NULL, NULL, NULL, NULL);
    BOOL Disable = TRUE;

    ok(Window != NULL, "CreateWindow: %lu\n", GetLastError());
    SetAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &Disable, sizeof(Disable));
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    if (InChild)
    {
        HWND Parent = Window;

        SetWindowPos(Parent, NULL, 0, 0, 2 * Width, 4 * Height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        Window = CreateWindowExW(0, L"PresentOptions", L"", WS_CHILD | WS_VISIBLE, 0, 0, Width, Height, Parent, NULL, NULL, NULL);
        ok(Window != NULL, "CreateWindow for the child: %lu\n", GetLastError());
        if (!Window)
        {
            DestroyWindow(Parent);
            return NULL;
        }
        UpdateWindow(Window);
    }
    Settle();
    return Window;
}

static HRESULT MakeChain(RENDERER *R, HWND Window, DXGI_FORMAT Format, DXGI_SWAP_EFFECT Effect, DXGI_SCALING Scaling,
                         DXGI_ALPHA_MODE Alpha, IDXGISwapChain3 **Chain)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    IDXGISwapChain1 *Chain1 = NULL;
    HRESULT Hr;

    Desc.Width = WIDTH;
    Desc.Height = HEIGHT;
    Desc.Format = Format;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.SwapEffect = Effect;
    Desc.Scaling = Scaling;
    Desc.AlphaMode = Alpha;
    *Chain = NULL;
    Hr = R->Factory->CreateSwapChainForHwnd(R->Device11 ? static_cast<IUnknown *>(R->Device11) : R->Queue, Window, &Desc, NULL,
                                            NULL, &Chain1);
    if (Chain1)
    {
        HRESULT Query = Chain1->QueryInterface(IID_IDXGISwapChain3, reinterpret_cast<void **>(Chain));

        ok(Query == S_OK, "%s: IDXGISwapChain3: %#lx\n", R->Name, Query);
        Chain1->Release();
    }
    return Hr;
}

static void CloseChain(RENDERER *R, IDXGISwapChain3 *Chain, HWND Window)
{
    if (R->Device11)
        R->Context->ClearState();
    Finish(R);
    if (Chain)
        Chain->Release();
    if (R->Device11)
        R->Context->Flush();
    DestroyWindow(GetAncestor(Window, GA_ROOT));
    Settle();
}

/* Fills the four quarters of the back buffer with their colors */
static void Fill(RENDERER *R, IDXGISwapChain3 *Chain, const float *const Colors[4])
{
    if (R->Device11)
    {
        ID3D11Texture2D *Buffer = NULL;
        ID3D11RenderTargetView *View = NULL;

        ok(Chain->GetBuffer(0, IID_ID3D11Texture2D, reinterpret_cast<void **>(&Buffer)) == S_OK, "GetBuffer failed\n");
        ok(Buffer && R->Device11->CreateRenderTargetView(Buffer, NULL, &View) == S_OK, "CreateRenderTargetView failed\n");
        for (int Index = 0; View && Index < 4; ++Index)
        {
            const D3D11_RECT Rect = { (Index & 1) * WIDTH / 2, (Index >> 1) * HEIGHT / 2, ((Index & 1) + 1) * WIDTH / 2,
                                      ((Index >> 1) + 1) * HEIGHT / 2 };

            R->Context1->ClearView(View, Colors[Index], &Rect, 1);
        }
        Drop(View);
        Drop(Buffer);
        return;
    }

    ID3D12Resource *Buffer = NULL;
    D3D12_CPU_DESCRIPTOR_HANDLE View = R->Heap->GetCPUDescriptorHandleForHeapStart();
    D3D12_RESOURCE_BARRIER Barrier = {};
    ID3D12CommandList *Lists[] = { R->List };

    ok(Chain->GetBuffer(Chain->GetCurrentBackBufferIndex(), IID_ID3D12Resource, reinterpret_cast<void **>(&Buffer)) == S_OK,
       "GetBuffer failed\n");
    if (!Buffer)
        return;
    R->Device12->CreateRenderTargetView(Buffer, NULL, View);
    R->Allocator->Reset();
    R->List->Reset(R->Allocator, NULL);
    Barrier.Transition.pResource = Buffer;
    Barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    Barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    Barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    R->List->ResourceBarrier(1, &Barrier);
    for (int Index = 0; Index < 4; ++Index)
    {
        const D3D12_RECT Rect = { (Index & 1) * WIDTH / 2, (Index >> 1) * HEIGHT / 2, ((Index & 1) + 1) * WIDTH / 2,
                                  ((Index >> 1) + 1) * HEIGHT / 2 };

        R->List->ClearRenderTargetView(View, Colors[Index], 1, &Rect);
    }
    Barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    Barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    R->List->ResourceBarrier(1, &Barrier);
    ok(R->List->Close() == S_OK, "Close failed\n");
    R->Queue->ExecuteCommandLists(1, Lists);
    ok(Finish(R), "%s: the draw did not finish\n", R->Name);
    Buffer->Release();
}

static HRESULT Show(RENDERER *R, IDXGISwapChain3 *Chain, const float *const Colors[4])
{
    HRESULT Hr;

    Fill(R, Chain, Colors);
    Hr = Chain->Present(0, 0);
    ok(Finish(R), "%s: the present did not finish\n", R->Name);
    Settle();
    return Hr;
}

static HRESULT ShowQuarters(RENDERER *R, IDXGISwapChain3 *Chain)
{
    static const float *const Colors[4] = { Red, Green, Blue, Yellow };

    return Show(R, Chain, Colors);
}

static HRESULT ShowColor(RENDERER *R, IDXGISwapChain3 *Chain, const float *Color)
{
    const float *const Colors[4] = { Color, Color, Color, Color };

    return Show(R, Chain, Colors);
}

static char Letter(COLORREF Color)
{
    switch (Color)
    {
        case RGB(255, 0, 0): return 'R';
        case RGB(0, 255, 0): return 'G';
        case RGB(0, 0, 255): return 'B';
        case RGB(255, 255, 0): return 'Y';
        case RGB(255, 0, 255): return 'M';
        case RGB(255, 255, 255): return 'w';
        case RGB(0, 0, 0): return 'k';
        case RGB(26, 26, 26): return 'd';
    }
    return '?';
}

/* The window as four rows of four letters */
static void CheckPicture(const char *Name, const char *Step, int Width, int Height, const char *Expected,
                         const char *Expected9974 = NULL)
{
    char Picture[20];
    HDC Screen = GetDC(NULL);
    int Length = 0;

    for (int Row = 0; Row < 4; ++Row)
    {
        for (int Column = 0; Column < 4; ++Column)
            Picture[Length++] = Letter(GetPixel(Screen, LEFT + (2 * Column + 1) * Width / 8, TOP + (2 * Row + 1) * Height / 8));
        Picture[Length++] = Row < 3 ? ' ' : 0;
    }
    ReleaseDC(NULL, Screen);
    ok(!strcmp(Picture, Expected) || broken(Build9974 && Expected9974 && !strcmp(Picture, Expected9974)),
       "%s, %s: the window shows %s, expected %s\n", Name, Step, Picture, Expected);
}

static void TestRotation(RENDERER *R)
{
    static const struct
    {
        UINT Rotation;
        HRESULT Result;
        const char *Picture, *Source;
    } Tests[] =
    {
        { 0, DXGI_ERROR_INVALID_CALL, "RRGG RRGG BBYY BBYY", "RRRR RRRR RRRR RRRR" },
        { 1, S_OK, "RRGG RRGG BBYY BBYY", "RRRR RRRR RRRR RRRR" },
        { 2, S_OK, "GGYY GGYY RRBB RRBB", "RRRR RRRR RRRR RRRR" },
        { 3, S_OK, "YYBB YYBB GGRR GGRR", "RRRR RRRR RRRR RRRR" },
        { 4, S_OK, "BBRR BBRR YYGG YYGG", "RRRR RRRR RRRR RRRR" },
        { 5, DXGI_ERROR_INVALID_CALL, "RRGG RRGG BBYY BBYY", "RRRR RRRR RRRR RRRR" },
    };
    char Step[64];

    for (UINT Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        HWND Window = MakeWindow(WIDTH, HEIGHT);
        DXGI_MODE_ROTATION Rotation = static_cast<DXGI_MODE_ROTATION>(77);
        IDXGISwapChain3 *Chain;
        HRESULT Hr = MakeChain(R, Window, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, DXGI_SCALING_STRETCH,
                               DXGI_ALPHA_MODE_UNSPECIFIED, &Chain);
        UINT Expected = Tests[Index].Result == S_OK ? Tests[Index].Rotation : DXGI_MODE_ROTATION_IDENTITY;

        ok(Hr == S_OK, "%s: CreateSwapChainForHwnd: %#lx\n", R->Name, Hr);
        if (Chain)
        {
            Hr = Chain->SetRotation(static_cast<DXGI_MODE_ROTATION>(Tests[Index].Rotation));
            ok(Hr == Tests[Index].Result, "%s: SetRotation(%u) returned %#lx, expected %#lx\n", R->Name, Tests[Index].Rotation, Hr,
               Tests[Index].Result);
            Hr = Chain->GetRotation(&Rotation);
            ok(Hr == S_OK && Rotation == Expected, "%s: GetRotation returned %#lx and %d, expected %u\n", R->Name, Hr, Rotation, Expected);
            ok(ShowQuarters(R, Chain) == S_OK, "%s: Present failed\n", R->Name);
            sprintf(Step, "rotation %u", Tests[Index].Rotation);
            CheckPicture(R->Name, Step, WIDTH, HEIGHT, Tests[Index].Picture);
            ok(Chain->SetSourceSize(WIDTH / 2, HEIGHT / 2) == S_OK, "%s: SetSourceSize failed\n", R->Name);
            ok(ShowQuarters(R, Chain) == S_OK, "%s: Present failed\n", R->Name);
            sprintf(Step, "rotation %u with a source size", Tests[Index].Rotation);
            CheckPicture(R->Name, Step, WIDTH, HEIGHT, Tests[Index].Source);
            ok(Chain->SetSourceSize(WIDTH, HEIGHT) == S_OK, "%s: SetSourceSize failed\n", R->Name);
            ok(Chain->SetRotation(DXGI_MODE_ROTATION_IDENTITY) == S_OK, "%s: SetRotation failed\n", R->Name);
            CheckPicture(R->Name, "rotation turned off, before a present", WIDTH, HEIGHT, Tests[Index].Source);
            ok(ShowQuarters(R, Chain) == S_OK, "%s: Present failed\n", R->Name);
            CheckPicture(R->Name, "rotation turned off", WIDTH, HEIGHT, "RRGG RRGG BBYY BBYY");
        }
        CloseChain(R, Chain, Window);
    }
    if (!R->Device11)
        return;
    for (UINT Index = 0; Index < 6; ++Index)
    {
        HWND Window = MakeWindow(WIDTH, HEIGHT);
        DXGI_MODE_ROTATION Rotation = static_cast<DXGI_MODE_ROTATION>(77);
        IDXGISwapChain3 *Chain;

        MakeChain(R, Window, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_SWAP_EFFECT_SEQUENTIAL, DXGI_SCALING_STRETCH, DXGI_ALPHA_MODE_UNSPECIFIED,
                  &Chain);
        ok(Chain != NULL, "No blt chain\n");
        if (Chain)
        {
            HRESULT Hr = Chain->SetRotation(static_cast<DXGI_MODE_ROTATION>(Index));

            ok(Hr == DXGI_ERROR_INVALID_CALL, "blt: SetRotation(%u) returned %#lx\n", Index, Hr);
            Hr = Chain->GetRotation(&Rotation);
            ok(Hr == DXGI_ERROR_INVALID_CALL && static_cast<UINT>(Rotation) == 77, "blt: GetRotation returned %#lx and %d\n", Hr, Rotation);
        }
        CloseChain(R, Chain, Window);
    }
}

static BOOL Near(COLORREF Color, DWORD Expected)
{
    return abs(static_cast<int>(GetRValue(Color)) - static_cast<int>(Expected >> 16 & 255)) <= 2 &&
           abs(static_cast<int>(GetGValue(Color)) - static_cast<int>(Expected >> 8 & 255)) <= 2 &&
           abs(static_cast<int>(GetBValue(Color)) - static_cast<int>(Expected & 255)) <= 2;
}

static void TestColorSpaces(RENDERER *R)
{
    static const struct
    {
        UINT Space;
        DWORD Grey, Mix, Over;
    } Spaces[] =
    {
        { DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, 0x808080, 0x4080bf, 0xff0080 },
        { DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709, 0xbcbcbc, 0x89bce1, 0xff00bc },
        { DXGI_COLOR_SPACE_RGB_STUDIO_G22_NONE_P709, 0x828282, 0x3882cc, 0xff0082 },
        { DXGI_COLOR_SPACE_RGB_STUDIO_G22_NONE_P2020, 0x838383, 0x0088d4, 0xff0084 },
        { DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020, 0xffffff, 0x00ffff, 0xff0000 },
        { DXGI_COLOR_SPACE_RGB_STUDIO_G2084_NONE_P2020, 0xffffff, 0x00ffff, 0xff0000 },
        { DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P2020, 0x808080, 0x0085c5, 0xff0082 },
        { 20 /* DXGI_COLOR_SPACE_RGB_STUDIO_G24_NONE_P709 */, 0x7c7c7c, 0x2d7cc9, 0xff067c },
        { 21 /* DXGI_COLOR_SPACE_RGB_STUDIO_G24_NONE_P2020 */, 0x7c7c7c, 0x0081d1, 0xff007c },
    };
    static const DXGI_FORMAT Formats[] = { DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM,
                                           DXGI_FORMAT_R16G16B16A16_FLOAT };
    static const float Grey[4] = { .5f, .5f, .5f, 1 }, Mix[4] = { .25f, .5f, .75f, 1 }, Over[4] = { 2, -1, .5f, 1 };

    for (UINT Index = 0; Index < ARRAYSIZE(Formats); ++Index)
    {
        const BOOL Linear = Formats[Index] == DXGI_FORMAT_R16G16B16A16_FLOAT;
        HWND Window = MakeWindow(WIDTH, HEIGHT);
        IDXGISwapChain3 *Chain;

        MakeChain(R, Window, Formats[Index], DXGI_SWAP_EFFECT_FLIP_DISCARD, DXGI_SCALING_STRETCH, DXGI_ALPHA_MODE_UNSPECIFIED, &Chain);
        ok(Chain != NULL, "%s: no chain of format %d\n", R->Name, Formats[Index]);
        for (UINT Space = 0; Chain && Space < 25; ++Space)
        {
            const DXGI_COLOR_SPACE_TYPE Type = static_cast<DXGI_COLOR_SPACE_TYPE>(Space);
            const float *const Inputs[] = { Grey, Mix, Over };
            HRESULT Hr, Expected;
            UINT Support = 99, Entry = 0;

            while (Entry < ARRAYSIZE(Spaces) && Spaces[Entry].Space != Space)
                ++Entry;
            if (Entry < ARRAYSIZE(Spaces) && (Space == DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709) != Linear)
                Entry = ARRAYSIZE(Spaces);
            Expected = Entry < ARRAYSIZE(Spaces) ? S_OK : E_INVALIDARG;
            Hr = Chain->CheckColorSpaceSupport(Type, &Support);
            ok(Hr == S_OK && Support == (Expected == S_OK ? 1u : 0u), "%s, format %d: support of color space %u is %#lx, %u\n", R->Name,
               Formats[Index], Space, Hr, Support);
            Hr = Chain->SetColorSpace1(Type);
            ok(Hr == Expected, "%s, format %d: SetColorSpace1(%u) returned %#lx, expected %#lx\n", R->Name, Formats[Index], Space, Hr,
               Expected);
            if (Entry == ARRAYSIZE(Spaces))
                continue;
            const DWORD Outputs[] = { Spaces[Entry].Grey, Spaces[Entry].Mix, Spaces[Entry].Over };

            for (UINT Color = 0; Color < 3; ++Color)
            {
                HDC Screen;
                COLORREF Pixel;

                ok(ShowColor(R, Chain, Inputs[Color]) == S_OK, "%s: Present failed\n", R->Name);
                Screen = GetDC(NULL);
                Pixel = GetPixel(Screen, LEFT + WIDTH / 2, TOP + HEIGHT / 2);
                ReleaseDC(NULL, Screen);
                ok(Near(Pixel, Outputs[Color]) || broken(Build9974 && Space >= 20 && Pixel == RGB(0, 0, 0)),
                   "%s, format %d, color space %u, color %u: %02x%02x%02x, expected %06lx\n", R->Name,
                   Formats[Index], Space, Color, GetRValue(Pixel), GetGValue(Pixel), GetBValue(Pixel), Outputs[Color]);
            }
        }
        CloseChain(R, Chain, Window);
    }
}

static void TestBltColorSpaces(RENDERER *R)
{
    static const DXGI_FORMAT Formats[] = { DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT };

    for (UINT Index = 0; Index < ARRAYSIZE(Formats); ++Index)
    {
        const UINT Only = Formats[Index] == DXGI_FORMAT_R16G16B16A16_FLOAT ? 1 : 0;
        HWND Window = MakeWindow(WIDTH, HEIGHT);
        IDXGISwapChain3 *Chain;

        MakeChain(R, Window, Formats[Index], DXGI_SWAP_EFFECT_SEQUENTIAL, DXGI_SCALING_STRETCH, DXGI_ALPHA_MODE_UNSPECIFIED, &Chain);
        ok(Chain != NULL, "blt: no chain of format %d\n", Formats[Index]);
        for (UINT Space = 0; Chain && Space < 25; ++Space)
        {
            UINT Support = 99;
            HRESULT Hr = Chain->CheckColorSpaceSupport(static_cast<DXGI_COLOR_SPACE_TYPE>(Space), &Support);
            HRESULT Set = Chain->SetColorSpace1(static_cast<DXGI_COLOR_SPACE_TYPE>(Space));

            ok(Hr == S_OK && Support == (Space == Only ? 1u : 0u), "blt, format %d, color space %u: %#lx, support %#x\n",
               Formats[Index], Space, Hr, Support);
            ok(Set == (Space == Only ? S_OK : E_INVALIDARG), "blt, format %d, color space %u: SetColorSpace1 gives %#lx\n",
               Formats[Index], Space, Set);
        }
        CloseChain(R, Chain, Window);
    }
}

static void TestScaling(RENDERER *R)
{
    static const struct
    {
        DXGI_SWAP_EFFECT Effect;
        DXGI_SCALING Scaling;
        HRESULT Result;
        const char *Presented, *Grown, *Larger9974;
    } Tests[] =
    {
        { DXGI_SWAP_EFFECT_FLIP_DISCARD, DXGI_SCALING_STRETCH, S_OK, "RRGG RRGG BBYY BBYY", "RRGG RRGG BBYY BBYY" },
        { DXGI_SWAP_EFFECT_FLIP_DISCARD, DXGI_SCALING_NONE, S_OK, "BYYY YYYY YYYY YYYY", "BYYY YYYY YYYY YYYY", "BYdd dddd dddd dddd" },
        { DXGI_SWAP_EFFECT_FLIP_DISCARD, DXGI_SCALING_ASPECT_RATIO_STRETCH, DXGI_ERROR_INVALID_CALL, NULL, NULL },
        { DXGI_SWAP_EFFECT_SEQUENTIAL, DXGI_SCALING_STRETCH, S_OK, "RRGG RRGG BBYY BBYY", "BYww wwww wwww wwww" },
        { DXGI_SWAP_EFFECT_SEQUENTIAL, DXGI_SCALING_NONE, DXGI_ERROR_INVALID_CALL, NULL, NULL },
        { DXGI_SWAP_EFFECT_SEQUENTIAL, DXGI_SCALING_ASPECT_RATIO_STRETCH, DXGI_ERROR_INVALID_CALL, NULL, NULL },
        { DXGI_SWAP_EFFECT_DISCARD, DXGI_SCALING_STRETCH, S_OK, "RRGG RRGG BBYY BBYY", "BYww wwww wwww wwww" },
        { DXGI_SWAP_EFFECT_DISCARD, DXGI_SCALING_NONE, DXGI_ERROR_INVALID_CALL, NULL, NULL },
        { DXGI_SWAP_EFFECT_DISCARD, DXGI_SCALING_ASPECT_RATIO_STRETCH, DXGI_ERROR_INVALID_CALL, NULL, NULL },
    };
    const DXGI_RGBA Background = { 1, 0, 1, 1 };
    char Step[64];

    for (UINT Index = 0; Index < (R->Device11 ? ARRAYSIZE(Tests) : 3); ++Index)
    {
        HWND Window = MakeWindow(WIDTH, HEIGHT);
        IDXGISwapChain3 *Chain;
        HRESULT Hr = MakeChain(R, Window, DXGI_FORMAT_B8G8R8A8_UNORM, Tests[Index].Effect, Tests[Index].Scaling, DXGI_ALPHA_MODE_UNSPECIFIED,
                               &Chain);

        ok(Hr == Tests[Index].Result, "%s: effect %d, scaling %d returned %#lx, expected %#lx\n", R->Name, Tests[Index].Effect,
           Tests[Index].Scaling, Hr, Tests[Index].Result);
        if (Chain && Tests[Index].Result == S_OK)
        {
            ok(ShowQuarters(R, Chain) == S_OK, "%s: Present failed\n", R->Name);
            sprintf(Step, "effect %d, scaling %d, same size", Tests[Index].Effect, Tests[Index].Scaling);
            CheckPicture(R->Name, Step, WIDTH, HEIGHT, "RRGG RRGG BBYY BBYY");
            SetWindowPos(Window, NULL, 0, 0, 2 * WIDTH, 4 * HEIGHT, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            Settle();
            sprintf(Step, "effect %d, scaling %d, window grown", Tests[Index].Effect, Tests[Index].Scaling);
            CheckPicture(R->Name, Step, 2 * WIDTH, 4 * HEIGHT, Tests[Index].Grown, Tests[Index].Larger9974);
            ok(ShowQuarters(R, Chain) == S_OK, "%s: Present failed\n", R->Name);
            sprintf(Step, "effect %d, scaling %d, presented again", Tests[Index].Effect, Tests[Index].Scaling);
            CheckPicture(R->Name, Step, 2 * WIDTH, 4 * HEIGHT, Tests[Index].Presented, Tests[Index].Larger9974);
            if (Tests[Index].Scaling == DXGI_SCALING_NONE)
            {
                HDC Screen = GetDC(NULL);
                const COLORREF Beside = GetPixel(Screen, LEFT + WIDTH + WIDTH / 2, TOP + HEIGHT / 4);
                const COLORREF Below = GetPixel(Screen, LEFT + WIDTH / 4, TOP + HEIGHT + HEIGHT / 2);

                ReleaseDC(NULL, Screen);
                ok((Beside == RGB(255, 255, 0) && Below == RGB(255, 255, 0)) ||
                   broken(Build9974 && Beside == RGB(26, 26, 26) && Below == RGB(26, 26, 26)),
                   "%s: beside the frame %06lx, below it %06lx\n", R->Name, Beside, Below);
            }
            ok(Chain->SetBackgroundColor(&Background) == S_OK, "%s: SetBackgroundColor failed\n", R->Name);
            ok(ShowQuarters(R, Chain) == S_OK, "%s: Present failed\n", R->Name);
            sprintf(Step, "effect %d, scaling %d, background color", Tests[Index].Effect, Tests[Index].Scaling);
            CheckPicture(R->Name, Step, 2 * WIDTH, 4 * HEIGHT, Tests[Index].Presented, Tests[Index].Larger9974);
            SetWindowPos(Window, NULL, 0, 0, WIDTH / 2, HEIGHT / 2, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            Settle();
            ok(ShowQuarters(R, Chain) == S_OK, "%s: Present failed\n", R->Name);
            sprintf(Step, "effect %d, scaling %d, smaller window", Tests[Index].Effect, Tests[Index].Scaling);
            CheckPicture(R->Name, Step, WIDTH / 2, HEIGHT / 2,
                         Tests[Index].Scaling == DXGI_SCALING_NONE ? "RRRR RRRR RRRR RRRR" : "RRGG RRGG BBYY BBYY");
        }
        CloseChain(R, Chain, Window);
    }
}

static void TestAlpha(RENDERER *R)
{
    static const DXGI_SWAP_EFFECT Effects[] = { DXGI_SWAP_EFFECT_FLIP_DISCARD, DXGI_SWAP_EFFECT_SEQUENTIAL, DXGI_SWAP_EFFECT_DISCARD };

    for (UINT Index = 0; Index < (R->Device11 ? ARRAYSIZE(Effects) : 1); ++Index)
    {
        for (UINT Alpha = DXGI_ALPHA_MODE_UNSPECIFIED; Alpha <= DXGI_ALPHA_MODE_IGNORE; ++Alpha)
        {
            const HRESULT Expected = Alpha == DXGI_ALPHA_MODE_PREMULTIPLIED || Alpha == DXGI_ALPHA_MODE_STRAIGHT
                                     ? DXGI_ERROR_INVALID_CALL : S_OK;
            HWND Window = MakeWindow(WIDTH, HEIGHT);
            IDXGISwapChain3 *Chain;
            HRESULT Hr = MakeChain(R, Window, DXGI_FORMAT_B8G8R8A8_UNORM, Effects[Index], DXGI_SCALING_STRETCH,
                                   static_cast<DXGI_ALPHA_MODE>(Alpha), &Chain);

            ok(Hr == Expected, "%s: effect %d, alpha mode %u returned %#lx, expected %#lx\n", R->Name, Effects[Index], Alpha, Hr, Expected);
            CloseChain(R, Chain, Window);
        }
    }
}

static void TestDirty(RENDERER *R)
{
    static const DXGI_SWAP_EFFECT Effects[] = { DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, DXGI_SWAP_EFFECT_SEQUENTIAL };
    static const float *const Colors[4] = { Magenta, Magenta, Magenta, Magenta };

    for (UINT Index = 0; Index < ARRAYSIZE(Effects); ++Index)
    {
        HWND Window = MakeWindow(WIDTH, HEIGHT);
        RECT Dirty[] = { { 0, 0, WIDTH / 2, HEIGHT / 2 }, { WIDTH / 2, HEIGHT / 2, WIDTH, HEIGHT } };
        DXGI_PRESENT_PARAMETERS Parameters = {};
        IDXGISwapChain3 *Chain;
        char Step[64];

        MakeChain(R, Window, DXGI_FORMAT_B8G8R8A8_UNORM, Effects[Index], DXGI_SCALING_STRETCH, DXGI_ALPHA_MODE_UNSPECIFIED, &Chain);
        ok(Chain != NULL, "%s: no chain\n", R->Name);
        if (Chain)
        {
            ok(ShowQuarters(R, Chain) == S_OK && ShowQuarters(R, Chain) == S_OK, "%s: Present failed\n", R->Name);
            /* A flip chain may show everything between two rectangles */
            for (UINT Count = 1; Count <= (Effects[Index] == DXGI_SWAP_EFFECT_SEQUENTIAL ? 2u : 1u); ++Count)
            {
                Fill(R, Chain, Colors);
                Parameters.DirtyRectsCount = Count;
                Parameters.pDirtyRects = Dirty;
                ok(Chain->Present1(0, 0, &Parameters) == S_OK, "%s: Present1 failed\n", R->Name);
                ok(Finish(R), "%s: the present did not finish\n", R->Name);
                Settle();
                sprintf(Step, "effect %d, %u dirty rectangles", Effects[Index], Count);
                CheckPicture(R->Name, Step, WIDTH, HEIGHT, Count == 1 ? "MMGG MMGG BBYY BBYY" : "MMGG MMGG BBMM BBMM");
            }
        }
        CloseChain(R, Chain, Window);
    }
}

static void TestAll(RENDERER *R)
{
    TestRotation(R);
    TestColorSpaces(R);
    if (R->Device11)
        TestBltColorSpaces(R);
    TestScaling(R);
    TestAlpha(R);
    /* A Direct3D 12 chain shows its buffers without a copy, so the whole buffer has to be right */
    if (R->Device11)
        TestDirty(R);

    InChild = TRUE;
    R->Name = R->Device11 ? "D3D11 in a child window" : "D3D12 in a child window";
    TestRotation(R);
    TestColorSpaces(R);
    TestScaling(R);
    InChild = FALSE;
}

static BOOL Open11(RENDERER *R)
{
    HMODULE Runtime = LoadLibraryW(L"d3d11.dll");
    PFN_D3D11_CREATE_DEVICE Create = Runtime ? reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(Runtime, "D3D11CreateDevice")) : NULL;
    const D3D11_QUERY_DESC Desc = { D3D11_QUERY_EVENT, 0 };
    IDXGIDevice *Dxgi = NULL;
    IDXGIAdapter *Adapter = NULL;

    R->Name = "D3D11";
    if (!Create || FAILED(Create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION,
                                 &R->Device11, NULL, &R->Context)))
        return FALSE;
    R->Context->QueryInterface(IID_ID3D11DeviceContext1, reinterpret_cast<void **>(&R->Context1));
    R->Device11->CreateQuery(&Desc, &R->Query);
    R->Device11->QueryInterface(IID_IDXGIDevice, reinterpret_cast<void **>(&Dxgi));
    if (Dxgi)
        Dxgi->GetAdapter(&Adapter);
    if (Adapter)
        Adapter->GetParent(IID_IDXGIFactory2, reinterpret_cast<void **>(&R->Factory));
    Drop(Adapter);
    Drop(Dxgi);
    return R->Factory && R->Context1 && R->Query;
}

static BOOL Open12(RENDERER *R, IDXGIFactory2 *Factory)
{
    HMODULE Runtime = LoadLibraryW(L"d3d12.dll");
    PFN_D3D12_CREATE_DEVICE Create = Runtime ? reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(Runtime, "D3D12CreateDevice")) : NULL;
    const D3D12_COMMAND_QUEUE_DESC QueueDesc = { D3D12_COMMAND_LIST_TYPE_DIRECT, 0, D3D12_COMMAND_QUEUE_FLAG_NONE, 0 };
    const D3D12_DESCRIPTOR_HEAP_DESC HeapDesc = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };

    R->Name = "D3D12";
    R->Factory = Factory;
    R->Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!Create || FAILED(Create(NULL, D3D_FEATURE_LEVEL_11_0, IID_ID3D12Device, reinterpret_cast<void **>(&R->Device12))))
        return FALSE;
    R->Device12->CreateCommandQueue(&QueueDesc, IID_ID3D12CommandQueue, reinterpret_cast<void **>(&R->Queue));
    R->Device12->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_ID3D12CommandAllocator, reinterpret_cast<void **>(&R->Allocator));
    R->Device12->CreateDescriptorHeap(&HeapDesc, IID_ID3D12DescriptorHeap, reinterpret_cast<void **>(&R->Heap));
    R->Device12->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_ID3D12Fence, reinterpret_cast<void **>(&R->Fence));
    if (R->Allocator)
        R->Device12->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, R->Allocator, NULL, IID_ID3D12GraphicsCommandList,
                                       reinterpret_cast<void **>(&R->List));
    if (R->List)
        R->List->Close();
    return R->Queue && R->List && R->Heap && R->Fence && R->Event;
}

START_TEST(present_options)
{
    HMODULE Dwm = LoadLibraryW(L"dwmapi.dll");
    RENDERER D3D11 = {}, D3D12 = {};
    WNDCLASSW Class = {};

    Flush = reinterpret_cast<FLUSH>(GetProcAddress(Dwm, "DwmFlush"));
    SetAttribute = reinterpret_cast<SET_ATTRIBUTE>(GetProcAddress(Dwm, "DwmSetWindowAttribute"));
    if (!Flush || !SetAttribute)
    {
        skip("No DWM functions\n");
        return;
    }
    Build9974 = IsBuild9974();
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"PresentOptions";
    Class.hbrBackground = static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
    ok(RegisterClassW(&Class) != 0, "RegisterClass: %lu\n", GetLastError());
    if (Open11(&D3D11))
    {
        TestAll(&D3D11);
        if (Open12(&D3D12, D3D11.Factory))
            TestAll(&D3D12);
        else
            skip("No D3D12 device\n");
    }
    else
    {
        skip("No D3D11 device\n");
    }
    Drop(D3D12.Fence);
    Drop(D3D12.Heap);
    Drop(D3D12.List);
    Drop(D3D12.Allocator);
    Drop(D3D12.Queue);
    Drop(D3D12.Device12);
    if (D3D12.Event)
        CloseHandle(D3D12.Event);
    Drop(D3D11.Query);
    Drop(D3D11.Context1);
    Drop(D3D11.Context);
    Drop(D3D11.Factory);
    Drop(D3D11.Device11);
}
