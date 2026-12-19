/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Argument and ownership rules of the display output methods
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
        HRESULT Hr_ = (expression); \
        ok(Hr_ == (expected), "%s: %s returned %#lx\n", Stage, #expression, Hr_); \
    } while (0)

static void TestUnowned(const char *Stage, IDXGIOutput *Output, IDXGISurface *Surface)
{
    static DXGI_GAMMA_CONTROL Gamma;
    static DXGI_GAMMA_CONTROL_CAPABILITIES Caps;
    DXGI_FRAME_STATISTICS Stats;

    CHECK(DXGI_ERROR_INVALID_CALL, Output->GetGammaControlCapabilities(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, Output->GetGammaControlCapabilities(&Caps));
    CHECK(DXGI_ERROR_INVALID_CALL, Output->GetGammaControl(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, Output->GetGammaControl(&Gamma));
    CHECK(DXGI_ERROR_INVALID_CALL, Output->SetGammaControl(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, Output->SetGammaControl(&Gamma));
    CHECK(S_OK, Output->SetDisplaySurface(NULL));
    CHECK(S_OK, Output->SetDisplaySurface(Surface));
    CHECK(DXGI_ERROR_INVALID_CALL, Output->GetDisplaySurfaceData(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, Output->GetDisplaySurfaceData(Surface));
    CHECK(DXGI_ERROR_INVALID_CALL, Output->GetFrameStatistics(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, Output->GetFrameStatistics(&Stats));
}

static void TestOwned(const char *Stage, IDXGIOutput *Output)
{
    static DXGI_GAMMA_CONTROL Set, Get;
    static DXGI_GAMMA_CONTROL_CAPABILITIES Caps;

    CHECK(DXGI_ERROR_INVALID_CALL, Output->GetGammaControlCapabilities(NULL));
    CHECK(S_OK, Output->GetGammaControlCapabilities(&Caps));
    ok(Caps.NumGammaControlPoints == 0 || Caps.NumGammaControlPoints == 256 || Caps.NumGammaControlPoints == 1025,
       "%s: %u control points\n", Stage, Caps.NumGammaControlPoints);
    ok(Caps.MinConvertedValue < Caps.MaxConvertedValue, "%s: %g to %g\n", Stage, Caps.MinConvertedValue, Caps.MaxConvertedValue);
    CHECK(DXGI_ERROR_INVALID_CALL, Output->GetGammaControl(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, Output->GetGammaControl(&Get));
    CHECK(DXGI_ERROR_INVALID_CALL, Output->SetGammaControl(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, Output->GetFrameStatistics(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, Output->GetDisplaySurfaceData(NULL));
    CHECK(S_OK, Output->SetDisplaySurface(NULL));

    Set.Scale.Red = Set.Scale.Green = Set.Scale.Blue = 1.0f;
    for (UINT i = 0; i < ARRAYSIZE(Set.GammaCurve); ++i)
    {
        Set.GammaCurve[i].Red = i < 256 ? i * 0.9f / 255.0f : 0.9f;
        Set.GammaCurve[i].Green = i < 256 ? i * 0.8f / 255.0f : 0.8f;
        Set.GammaCurve[i].Blue = i < 256 ? i * 0.7f / 255.0f : 0.7f;
    }
    CHECK(S_OK, Output->SetGammaControl(&Set));
    CHECK(S_OK, Output->GetGammaControl(&Get));
    ok(!memcmp(&Set, &Get, sizeof(Set)), "%s: the gamma control changed\n", Stage);
}

static void TestFullscreen(const char *Stage, IDXGIOutput *Bystander, IDXGISwapChain *SwapChain, IDXGISurface *Surface)
{
    IDXGIOutput *Target = NULL, *Containing = NULL;
    BOOL Fullscreen = FALSE;
    HRESULT Hr = SwapChain->SetFullscreenState(TRUE, NULL);
    MSG Msg;

    ok(Hr == S_OK || broken(Hr == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE), "%s: SetFullscreenState returned %#lx\n", Stage, Hr);
    if (FAILED(Hr))
        return;
    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
    CHECK(S_OK, SwapChain->GetFullscreenState(&Fullscreen, &Target));
    CHECK(S_OK, SwapChain->GetContainingOutput(&Containing));
    ok(Fullscreen && Target && Containing == Target, "%s: fullscreen %d, target %p, containing output %p\n", Stage,
       Fullscreen, Target, Containing);
    if (Target)
    {
        TestUnowned(Stage, Bystander, Surface);
        TestOwned(Stage, Target);
        Target->ReleaseOwnership();
        CHECK(S_OK, Target->TakeOwnership(NULL, TRUE));
    }
    CHECK(S_OK, SwapChain->SetFullscreenState(FALSE, NULL));
    if (Target)
        TestUnowned("released", Target, Surface);
    if (Containing)
        Containing->Release();
    if (Target)
        Target->Release();
}

static void TestQueries(IDXGIOutput6 *Output, ID3D11Device *Device, ID3D12Device *Device12)
{
    const char *Stage = "queries";
    const DXGI_FORMAT Good = DXGI_FORMAT_B8G8R8A8_UNORM;
    const DXGI_COLOR_SPACE_TYPE Space = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    IDXGIOutputDuplication *Duplication = NULL;
    IDXGIOutput *First = NULL, *Second = NULL;
    IDXGIAdapter *Adapter = NULL;
    UINT Flags;
    HRESULT Hr;

    CHECK(S_OK, Output->GetParent(IID_IDXGIAdapter, reinterpret_cast<void **>(&Adapter)));
    CHECK(S_OK, Adapter->EnumOutputs(0, &First));
    CHECK(S_OK, Adapter->EnumOutputs(0, &Second));
    ok(First != Second, "one output object was returned twice\n");
    First->Release();
    Second->Release();
    Adapter->Release();

    CHECK(E_INVALIDARG, Output->GetDesc1(NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, Output->GetDisplayModeList(Good, 0, NULL, NULL));
    CHECK(DXGI_ERROR_INVALID_CALL, Output->GetDisplayModeList1(Good, 0, NULL, NULL));
    CHECK(S_OK, Output->WaitForVBlank());

    CHECK(S_OK, Output->TakeOwnership(NULL, TRUE));
    CHECK(S_OK, Output->TakeOwnership(Output, TRUE));
    CHECK(S_OK, Output->TakeOwnership(Device, TRUE));
    CHECK(S_OK, Output->TakeOwnership(Device, FALSE));
    if (Device12)
        CHECK(DXGI_ERROR_INVALID_CALL, Output->TakeOwnership(Device12, TRUE));

    CHECK(E_INVALIDARG, Output->DuplicateOutput(NULL, NULL));
    CHECK(E_INVALIDARG, Output->DuplicateOutput(NULL, &Duplication));
    CHECK(E_INVALIDARG, Output->DuplicateOutput(Device, NULL));
    CHECK(E_INVALIDARG, Output->DuplicateOutput1(NULL, 0, 1, &Good, &Duplication));
    CHECK(E_INVALIDARG, Output->DuplicateOutput1(Device, 0, 1, &Good, NULL));
    Duplication = NULL;
    Hr = Output->DuplicateOutput1(Device, DXGI_OUTDUPL_COMPOSITED_UI_CAPTURE_ONLY, 1, &Good, &Duplication);
    ok(Hr == S_OK || Hr == DXGI_ERROR_NON_COMPOSITED_UI, "composited duplication returned %#lx\n", Hr);
    if (Duplication)
        Duplication->Release();

    Flags = 0x77777777;
    CHECK(E_INVALIDARG, Output->CheckOverlaySupport(Good, NULL, &Flags));
    CHECK(E_INVALIDARG, Output->CheckOverlaySupport(Good, Device, NULL));
    CHECK(S_OK, Output->CheckOverlaySupport(Good, Device, &Flags));
    ok(!(Flags & ~(DXGI_OVERLAY_SUPPORT_FLAG_DIRECT | DXGI_OVERLAY_SUPPORT_FLAG_SCALING)), "overlay flags %#x\n", Flags);
    CHECK(E_INVALIDARG, Output->CheckOverlayColorSpaceSupport(Good, Space, NULL, &Flags));
    CHECK(E_INVALIDARG, Output->CheckOverlayColorSpaceSupport(Good, Space, Device, NULL));
    CHECK(E_NOINTERFACE, Output->CheckOverlayColorSpaceSupport(Good, Space, Output, &Flags));
    Flags = 0x77777777;
    CHECK(S_OK, Output->CheckOverlayColorSpaceSupport(Good, Space, Device, &Flags));
    ok(!(Flags & ~DXGI_OVERLAY_COLOR_SPACE_SUPPORT_FLAG_PRESENT), "overlay color space flags %#x\n", Flags);
    CHECK(E_INVALIDARG, Output->CheckHardwareCompositionSupport(NULL));
    Flags = 0x77777777;
    CHECK(S_OK, Output->CheckHardwareCompositionSupport(&Flags));
    ok(!(Flags & ~7), "hardware composition flags %#x\n", Flags);
}

static void TestSwapChain(const char *Stage, IDXGIFactory2 *Factory, IUnknown *Owner, IDXGIOutput *Output, IDXGISurface *Surface)
{
    DXGI_SWAP_CHAIN_DESC Desc = {};
    IDXGISwapChain *SwapChain = NULL;
    HRESULT Hr;

    Desc.BufferDesc.Width = Desc.BufferDesc.Height = 64;
    Desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    Desc.Windowed = TRUE;
    Desc.OutputWindow = CreateWindowW(L"static", L"", WS_POPUP | WS_VISIBLE, 0, 0, 64, 64, NULL, NULL, NULL, NULL);
    Hr = Factory->CreateSwapChain(Owner, &Desc, &SwapChain);
    ok(Hr == S_OK || broken(Hr == E_INVALIDARG), "%s: CreateSwapChain returned %#lx\n", Stage, Hr);
    if (SwapChain)
    {
        TestUnowned(Stage, Output, Surface);
        TestFullscreen(Stage, Output, SwapChain, Surface);
        TestUnowned(Stage, Output, Surface);
        SwapChain->Release();
    }
    DestroyWindow(Desc.OutputWindow);
}

START_TEST(output_rules)
{
    CREATE_FACTORY1 CreateFactory = reinterpret_cast<CREATE_FACTORY1>(GetProcAddress(LoadLibraryW(L"dxgi.dll"), "CreateDXGIFactory1"));
    PFN_D3D11_CREATE_DEVICE CreateDevice = reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice"));
    PFN_D3D12_CREATE_DEVICE CreateDevice12 = reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(LoadLibraryW(L"d3d12.dll"), "D3D12CreateDevice"));
    D3D11_TEXTURE2D_DESC TextureDesc = {64, 64, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET};
    D3D12_COMMAND_QUEUE_DESC QueueDesc = {};
    ID3D12CommandQueue *Queue = NULL;
    ID3D11Texture2D *Texture = NULL;
    ID3D12Device *Device12 = NULL;
    IDXGISurface *Surface = NULL;
    IDXGIFactory2 *Factory = NULL;
    ID3D11Device *Device = NULL;
    IDXGIOutput6 *Output = NULL;
    IDXGIAdapter1 *Adapter;
    IDXGIOutput *Base = NULL;

    ok(CreateFactory && CreateDevice, "missing entry points\n");
    if (!CreateFactory || !CreateDevice || FAILED(CreateFactory(IID_IDXGIFactory2, reinterpret_cast<void **>(&Factory))))
        return;
    for (UINT a = 0; !Base && SUCCEEDED(Factory->EnumAdapters1(a, &Adapter)); ++a)
    {
        if (SUCCEEDED(Adapter->EnumOutputs(0, &Base)))
        {
            CreateDevice(Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, NULL);
            if (CreateDevice12)
                CreateDevice12(Adapter, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), reinterpret_cast<void **>(&Device12));
        }
        Adapter->Release();
    }
    if (!Base)
        skip("no output\n");
    else if (Device && SUCCEEDED(Base->QueryInterface(IID_IDXGIOutput6, reinterpret_cast<void **>(&Output))))
    {
        Device->CreateTexture2D(&TextureDesc, NULL, &Texture);
        Texture->QueryInterface(IID_IDXGISurface, reinterpret_cast<void **>(&Surface));
        TestQueries(Output, Device, Device12);
        TestSwapChain("D3D11", Factory, Device, Output, Surface);
        if (Device12 && SUCCEEDED(Device12->CreateCommandQueue(&QueueDesc, __uuidof(ID3D12CommandQueue), reinterpret_cast<void **>(&Queue))))
        {
            TestSwapChain("D3D12", Factory, Queue, Output, Surface);
            Queue->Release();
        }
        else
            skip("no D3D12 device\n");
        Surface->Release();
        Texture->Release();
        Output->Release();
    }
    else
        ok(0, "no device or output interface\n");
    if (Device12)
        Device12->Release();
    if (Device)
        Device->Release();
    if (Base)
        Base->Release();
    Factory->Release();
}
