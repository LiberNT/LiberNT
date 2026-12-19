/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Argument and state rules of the swap chain methods
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_6.h>

typedef HRESULT (WINAPI *CREATE_FACTORY1)(REFIID, void **);

#define CHECK(expected, expression) \
    do { \
        HRESULT Expected_ = (expected), Hr_ = (expression); \
        ok(Hr_ == Expected_, "%s: %s returned %#lx, expected %#lx\n", C.Name, #expression, Hr_, Expected_); \
    } while (0)

static IDXGIFactory2 *Factory;

struct CHAIN
{
    const char *Name;
    DXGI_SWAP_EFFECT Effect;
    UINT Count, Flags;
    IUnknown *Owner;
    HWND Window;
    IDXGISwapChain4 *Chain;

    bool Flip() const { return Effect == DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL || Effect == DXGI_SWAP_EFFECT_FLIP_DISCARD; }

    bool Create()
    {
        DXGI_SWAP_CHAIN_DESC1 Desc = {64, 48, DXGI_FORMAT_R8G8B8A8_UNORM, FALSE, {1, 0}, DXGI_USAGE_RENDER_TARGET_OUTPUT, Count,
            DXGI_SCALING_STRETCH, Effect, DXGI_ALPHA_MODE_UNSPECIFIED, Flags};
        IDXGISwapChain1 *Base = NULL;

        Chain = NULL;
        Window = CreateWindowW(L"static", L"", WS_POPUP | WS_VISIBLE, 0, 0, 64, 48, NULL, NULL, NULL, NULL);
        Factory->CreateSwapChainForHwnd(Owner, Window, &Desc, NULL, NULL, &Base);
        if (Base)
        {
            Base->QueryInterface(IID_IDXGISwapChain4, reinterpret_cast<void **>(&Chain));
            Base->Release();
        }
        if (!Chain)
            Destroy();
        return Chain != NULL;
    }

    void Destroy()
    {
        if (Chain)
            Chain->Release();
        DestroyWindow(Window);
    }
};

static void TestNull(CHAIN &C)
{
    ID3D12CommandQueue *Queue = NULL;
    const bool D3D12 = SUCCEEDED(C.Owner->QueryInterface(__uuidof(ID3D12CommandQueue), reinterpret_cast<void **>(&Queue)));

    if (Queue)
        Queue->Release();
    CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->GetFrameStatistics(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->GetLastPresentCount(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->GetHwnd(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->GetContainingOutput(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->GetRestrictToOutput(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->GetRotation(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->GetSourceSize(NULL, NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->GetBuffer(0, IID_IUnknown, NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->GetBackgroundColor(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->SetBackgroundColor(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->GetMaximumFrameLatency(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->ResizeTarget(NULL));
    CHECK(E_INVALIDARG, C.Chain->GetDesc(NULL));
    CHECK(E_INVALIDARG, C.Chain->GetDesc1(NULL));
    CHECK(E_INVALIDARG, C.Chain->GetFullscreenDesc(NULL));
    CHECK(E_POINTER, C.Chain->GetDevice(IID_IUnknown, NULL));
    CHECK(S_OK, C.Chain->GetFullscreenState(NULL, NULL));
    CHECK((C.Flags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT) && !D3D12 ? DXGI_ERROR_INVALID_CALL : S_OK,
          C.Chain->SetFullscreenState(FALSE, NULL));
}

static void CheckStatistics(CHAIN &C, HRESULT Expected, UINT Presents)
{
    DXGI_FRAME_STATISTICS Stats;
    UINT Last = 0x77;

    memset(&Stats, 0x77, sizeof(Stats));
    CHECK(Expected, C.Chain->GetFrameStatistics(&Stats));
    CHECK(S_OK, C.Chain->GetLastPresentCount(&Last));
    ok(Last == Presents, "%s: %u presents, expected %u\n", C.Name, Last, Presents);
    ok(Stats.PresentCount <= Presents, "%s: present %u of %u\n", C.Name, Stats.PresentCount, Presents);
    ok(Stats.PresentRefreshCount <= Stats.SyncRefreshCount, "%s: refresh %u of %u\n", C.Name, Stats.PresentRefreshCount, Stats.SyncRefreshCount);
    ok(!Stats.SyncGPUTime.QuadPart, "%s: gpu time %I64d\n", C.Name, Stats.SyncGPUTime.QuadPart);
    if (Presents && C.Flip())
        ok(Stats.SyncQPCTime.QuadPart != 0, "%s: no sync time\n", C.Name);
    else
        ok(!Stats.PresentCount && !Stats.SyncRefreshCount && !Stats.SyncQPCTime.QuadPart, "%s: present %u, refresh %u, time %I64d\n",
           C.Name, Stats.PresentCount, Stats.SyncRefreshCount, Stats.SyncQPCTime.QuadPart);
}

static void TestStatistics(CHAIN &C)
{
    const HRESULT Idle = C.Flip() ? S_OK : DXGI_ERROR_UNSUPPORTED;

    CheckStatistics(C, C.Flip() ? DXGI_ERROR_FRAME_STATISTICS_DISJOINT : DXGI_ERROR_UNSUPPORTED, 0);
    CheckStatistics(C, Idle, 0);
    for (UINT i = 1; i < 4; ++i)
    {
        CHECK(S_OK, C.Chain->Present(0, 0));
        CheckStatistics(C, !C.Flip() || i == 1 ? DXGI_ERROR_FRAME_STATISTICS_DISJOINT : S_OK, i);
        CheckStatistics(C, Idle, i);
        CHECK(S_OK, C.Chain->Present(0, DXGI_PRESENT_TEST));
        CheckStatistics(C, Idle, i);
    }
}

static void TestProperties(CHAIN &C)
{
    static const DXGI_RGBA Colors[] = {{1, 1, 1, 1}, {0.5f, 0.25f, 0.75f, 1}, {0.5f, 0, 0, 0}, {1.5f, 0, 0, 1}, {-0.5f, 0, 0, 1}, {0, 0, 0, 2}};
    DXGI_RGBA Color = {}, Kept = {0, 0, 0, 1};
    UINT Width = 0, Height = 0;

    CHECK(S_OK, C.Chain->GetBackgroundColor(&Color));
    ok(!memcmp(&Color, &Kept, sizeof(Color)), "%s: initial color %g %g %g %g\n", C.Name, Color.r, Color.g, Color.b, Color.a);
    for (UINT i = 0; i < ARRAYSIZE(Colors); ++i)
    {
        CHECK(i < 3 ? S_OK : DXGI_ERROR_INVALID_CALL, C.Chain->SetBackgroundColor(&Colors[i]));
        if (i < 3)
            Kept = Colors[i];
        CHECK(S_OK, C.Chain->GetBackgroundColor(&Color));
        ok(!memcmp(&Color, &Kept, sizeof(Color)), "%s: color %u is %g %g %g %g\n", C.Name, i, Color.r, Color.g, Color.b, Color.a);
    }
    for (UINT i = 0; i < 6; ++i)
    {
        DXGI_MODE_ROTATION Rotation = static_cast<DXGI_MODE_ROTATION>(0x77);
        HRESULT Hr = C.Chain->SetRotation(static_cast<DXGI_MODE_ROTATION>(i));
        HRESULT Expected = C.Flip() && i >= DXGI_MODE_ROTATION_IDENTITY && i <= DXGI_MODE_ROTATION_ROTATE270 ? S_OK : DXGI_ERROR_INVALID_CALL;

        ok(Hr == Expected || (Expected == S_OK && i != DXGI_MODE_ROTATION_IDENTITY && is_reactos() && Hr == DXGI_ERROR_UNSUPPORTED),
           "%s: SetRotation(%u) returned %#lx\n", C.Name, i, Hr);
        CHECK(C.Flip() ? S_OK : DXGI_ERROR_INVALID_CALL, C.Chain->GetRotation(&Rotation));
        if (C.Flip() && Hr == S_OK)
            ok(static_cast<UINT>(Rotation) == i, "%s: rotation %u, expected %u\n", C.Name, Rotation, i);
    }
    CHECK(C.Flip() ? S_OK : DXGI_ERROR_INVALID_CALL, C.Chain->SetSourceSize(32, 16));
    CHECK(S_OK, C.Chain->GetSourceSize(&Width, &Height));
    ok(Width == (C.Flip() ? 32 : 64) && Height == (C.Flip() ? 16 : 48), "%s: source size %ux%u\n", C.Name, Width, Height);
    CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->SetSourceSize(65, 48));
}

static void TestPresent(CHAIN &C)
{
    static RECT Rects[] = {{0, 0, 8, 8}, {0, 0, 64, 48}, {4, 4, 4, 4}, {8, 8, 4, 4}, {0, 0, 65, 8}, {-1, 0, 8, 8}, {0, 0, 0, 0}};
    static const UINT Flags[] = {DXGI_PRESENT_STEREO_PREFER_RIGHT, DXGI_PRESENT_STEREO_TEMPORARY_MONO, DXGI_PRESENT_RESTRICT_TO_OUTPUT,
        DXGI_PRESENT_ALLOW_TEARING, 0x80, 0x400, 0x800, 0x1000, 0x80000000};
    const bool Sequential = C.Effect == DXGI_SWAP_EFFECT_SEQUENTIAL || C.Effect == DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    POINT Zero = {0, 0}, One = {1, 1}, Far = {-70, 0};

    CHECK(S_OK, C.Chain->Present(0, 0));
    for (UINT i = 0; i < ARRAYSIZE(Flags); ++i)
        CHECK(i < 4 || C.Flip() ? DXGI_ERROR_INVALID_CALL : S_OK, C.Chain->Present(0, Flags[i]));
    CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->Present(5, 0));
    for (UINT i = 0; i < ARRAYSIZE(Rects); ++i)
    {
        const bool Scrolls = i < 2 && C.Effect == DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        RECT Two[2] = {Rects[0], Rects[i]};
        DXGI_PRESENT_PARAMETERS Dirty = {2, Two, NULL, NULL}, Scroll = {0, NULL, &Rects[i], NULL};

        CHECK(i < 2 && Sequential ? S_OK : DXGI_ERROR_INVALID_CALL, C.Chain->Present1(0, 0, &Dirty));
        CHECK(Scrolls ? S_OK : DXGI_ERROR_INVALID_CALL, C.Chain->Present1(0, 0, &Scroll));
        Scroll.pScrollOffset = &Zero;
        CHECK(Scrolls ? S_OK : DXGI_ERROR_INVALID_CALL, C.Chain->Present1(0, 0, &Scroll));
        Scroll.pScrollOffset = &One;
        CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->Present1(0, 0, &Scroll));
        Scroll.pScrollOffset = &Far;
        CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->Present1(0, 0, &Scroll));
    }
    DXGI_PRESENT_PARAMETERS Uncounted = {0, Rects, NULL, NULL}, Offset = {0, NULL, NULL, &One};
    CHECK(S_OK, C.Chain->Present1(0, 0, &Uncounted));
    CHECK(S_OK, C.Chain->Present1(0, 0, &Offset));
}

static void TestFirstPresent(CHAIN &C)
{
    const bool Sequential = C.Effect == DXGI_SWAP_EFFECT_SEQUENTIAL || C.Effect == DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    const HRESULT Partial = Sequential ? S_OK : DXGI_ERROR_INVALID_CALL;
    RECT Rect = {0, 0, 8, 8}, Full = {0, 0, 64, 48};
    POINT Zero = {0, 0};
    DXGI_PRESENT_PARAMETERS Dirty = {1, &Rect, NULL, NULL}, Whole = {1, &Full, NULL, NULL}, Scroll = {0, NULL, &Rect, &Zero};
    RECT Two[2] = {Rect, Full};
    DXGI_PRESENT_PARAMETERS Both = {2, Two, NULL, NULL};

    for (UINT i = 0; i < 2; ++i)
    {
        CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->Present1(0, 0, &Dirty));
        CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->Present1(0, 0, &Scroll));
        CHECK(DXGI_ERROR_INVALID_CALL, C.Chain->Present1(0, 0, &Both));
        if (i)
            CHECK(Partial, C.Chain->Present1(0, 0, &Whole));
        if (!i || !Sequential)
            CHECK(S_OK, C.Chain->Present(0, 0));
        CHECK(Partial, C.Chain->Present1(0, 0, &Dirty));
        CHECK(C.Effect == DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL ? S_OK : DXGI_ERROR_INVALID_CALL, C.Chain->Present1(0, 0, &Scroll));
        CHECK(S_OK, C.Chain->ResizeBuffers(0, 64, 48, DXGI_FORMAT_UNKNOWN, C.Flags));
    }
}

static void TestResize(CHAIN &C, UINT Count, DXGI_FORMAT Format, UINT Flags, bool Held, HRESULT Expected)
{
    IUnknown *Buffer = NULL;
    HRESULT Hr;

    if (!C.Create())
    {
        ok(0, "%s: no chain\n", C.Name);
        return;
    }
    if (Held)
        C.Chain->GetBuffer(0, IID_IUnknown, reinterpret_cast<void **>(&Buffer));
    Hr = C.Chain->ResizeBuffers(Count, 64, 48, Format, C.Flags ^ Flags);
    ok(Hr == Expected, "%s: ResizeBuffers(%u, %u, %#x)%s returned %#lx, expected %#lx\n", C.Name, Count, Format, C.Flags ^ Flags,
       Held ? " with a buffer held" : "", Hr, Expected);
    if (Buffer)
        Buffer->Release();
    C.Destroy();
}

static void TestResizes(CHAIN &C, BOOL D3D12)
{
    static const DXGI_FORMAT Srgb[] = {DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB};
    const DXGI_FORMAT Same = DXGI_FORMAT_UNKNOWN;

    TestResize(C, 1, Same, 0, false, C.Flip() ? E_INVALIDARG : S_OK);
    TestResize(C, 2, Same, 0, false, S_OK);
    TestResize(C, 16, Same, 0, false, S_OK);
    TestResize(C, 17, Same, 0, false, E_INVALIDARG);
    TestResize(C, 17, Same, 0, true, E_INVALIDARG);
    TestResize(C, 0, Same, 0, true, DXGI_ERROR_INVALID_CALL);
    for (UINT i = 0; i < ARRAYSIZE(Srgb); ++i)
        TestResize(C, 0, Srgb[i], 0, false, C.Flip() ? E_INVALIDARG : S_OK);
    TestResize(C, 0, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, false, S_OK);
    TestResize(C, 0, DXGI_FORMAT_D24_UNORM_S8_UINT, 0, false, E_INVALIDARG);
    TestResize(C, 0, DXGI_FORMAT_D24_UNORM_S8_UINT, 0, true, C.Flip() ? E_INVALIDARG : DXGI_ERROR_INVALID_CALL);
    TestResize(C, 0, Same, DXGI_SWAP_CHAIN_FLAG_NONPREROTATED, false, DXGI_ERROR_INVALID_CALL);
    TestResize(C, 0, Same, DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH, false, S_OK);
    TestResize(C, 0, Same, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT, false, E_INVALIDARG);
    TestResize(C, 0, Same, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT, true, E_INVALIDARG);
    TestResize(C, 0, Same, DXGI_SWAP_CHAIN_FLAG_FULLSCREEN_VIDEO, false, DXGI_ERROR_INVALID_CALL);
    TestResize(C, 0, Same, DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING, false, E_INVALIDARG);
    TestResize(C, 0, Same, 0x2000, false, E_INVALIDARG);
    if (!D3D12)
    {
        TestResize(C, 0, Same, DXGI_SWAP_CHAIN_FLAG_RESTRICT_SHARED_RESOURCE_DRIVER, false, C.Flip() ? E_INVALIDARG : S_OK);
        TestResize(C, 0, Same, DXGI_SWAP_CHAIN_FLAG_HW_PROTECTED, false, C.Flip() ? E_INVALIDARG : S_OK);
    }
}

static void TestChain(CHAIN &C, BOOL D3D12)
{
    static void (*const Tests[])(CHAIN &) = {TestNull, TestStatistics, TestProperties, TestFirstPresent, TestPresent};

    for (UINT i = 0; i < ARRAYSIZE(Tests); ++i)
    {
        if (!C.Create())
        {
            if (D3D12)
                skip("%s: no swap chain\n", C.Name);
            else
                ok(0, "%s: no swap chain\n", C.Name);
            return;
        }
        Tests[i](C);
        C.Destroy();
    }
    TestResizes(C, D3D12);
}

START_TEST(swapchain_methods)
{
    CREATE_FACTORY1 CreateFactory = reinterpret_cast<CREATE_FACTORY1>(GetProcAddress(LoadLibraryW(L"dxgi.dll"), "CreateDXGIFactory1"));
    PFN_D3D11_CREATE_DEVICE CreateDevice = reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice"));
    PFN_D3D12_CREATE_DEVICE CreateDevice12 = reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(LoadLibraryW(L"d3d12.dll"), "D3D12CreateDevice"));
    CHAIN Chains[] =
    {
        {"discard", DXGI_SWAP_EFFECT_DISCARD, 1, 0}, {"sequential", DXGI_SWAP_EFFECT_SEQUENTIAL, 2, 0},
        {"flip sequential", DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, 2, 0}, {"flip discard", DXGI_SWAP_EFFECT_FLIP_DISCARD, 3, 0},
        {"waitable", DXGI_SWAP_EFFECT_FLIP_DISCARD, 2, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT},
    };
    CHAIN Chains12[] =
    {
        {"D3D12 flip sequential", DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, 2, 0}, {"D3D12 flip discard", DXGI_SWAP_EFFECT_FLIP_DISCARD, 3, 0},
        {"D3D12 waitable", DXGI_SWAP_EFFECT_FLIP_DISCARD, 2, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT},
    };
    D3D12_COMMAND_QUEUE_DESC QueueDesc = {};
    ID3D12CommandQueue *Queue = NULL;
    ID3D12Device *Device12 = NULL;
    IDXGIAdapter1 *Adapter = NULL;
    ID3D11Device *Device = NULL;

    ok(CreateFactory && CreateDevice, "missing entry points\n");
    if (!CreateFactory || !CreateDevice || FAILED(CreateFactory(IID_IDXGIFactory2, reinterpret_cast<void **>(&Factory))))
        return;
    ok(Factory->EnumAdapters1(0, &Adapter) == S_OK, "no adapter\n");
    CreateDevice(Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, NULL);
    ok(Device != NULL, "no device\n");
    for (UINT i = 0; Device && i < ARRAYSIZE(Chains); ++i)
    {
        Chains[i].Owner = Device;
        TestChain(Chains[i], FALSE);
    }
    if (CreateDevice12 && SUCCEEDED(CreateDevice12(Adapter, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), reinterpret_cast<void **>(&Device12)))
            && SUCCEEDED(Device12->CreateCommandQueue(&QueueDesc, __uuidof(ID3D12CommandQueue), reinterpret_cast<void **>(&Queue))))
    {
        for (UINT i = 0; i < ARRAYSIZE(Chains12); ++i)
        {
            Chains12[i].Owner = Queue;
            TestChain(Chains12[i], TRUE);
        }
        Queue->Release();
    }
    else
        skip("no D3D12 device\n");
    if (Device12)
        Device12->Release();
    if (Device)
        Device->Release();
    Adapter->Release();
    Factory->Release();
}
