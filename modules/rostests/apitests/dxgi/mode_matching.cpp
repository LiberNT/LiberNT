/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display mode descriptions accepted by an output and the mode chosen for them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <stdio.h>
#include <stdlib.h>

typedef HRESULT (WINAPI *CREATE_FACTORY1)(REFIID, void **);

static UINT Magnitude(INT Value)
{
    return Value < 0 ? 0u - static_cast<UINT>(Value) : static_cast<UINT>(Value);
}

static double Rate(const DXGI_RATIONAL &Value)
{
    return static_cast<double>(Value.Numerator) / Value.Denominator;
}

static double Distance(double Left, double Right)
{
    return Left < Right ? Right - Left : Left - Right;
}

struct MODES
{
    DXGI_MODE_DESC1 *Entries;
    UINT Count;
};

static MODES GetModes(IDXGIOutput1 *Output, DXGI_FORMAT Format, HRESULT &Hr)
{
    MODES Modes = {};
    Hr = Output->GetDisplayModeList1(Format, DXGI_ENUM_MODES_INTERLACED | DXGI_ENUM_MODES_SCALING,
                                             &Modes.Count, NULL);

    ok(Hr == S_OK || broken(Hr == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE), "mode count of format %u returned %#lx\n", Format, Hr);
    if (FAILED(Hr) || !Modes.Count)
        return Modes;
    Modes.Entries = static_cast<DXGI_MODE_DESC1 *>(calloc(Modes.Count, sizeof(*Modes.Entries)));
    Hr = Output->GetDisplayModeList1(Format, DXGI_ENUM_MODES_INTERLACED | DXGI_ENUM_MODES_SCALING,
                                     &Modes.Count, Modes.Entries);
    ok(Hr == S_OK, "mode list of format %u returned %#lx\n", Format, Hr);
    return Modes;
}

static void CheckNearest(const char *Name, const MODES &Modes, const DXGI_MODE_DESC1 &Wanted,
                         const DXGI_MODE_DESC1 &Found)
{
    UINT Area = Wanted.Width * Wanted.Height;
    UINT BestArea = ~0u;
    double BestRate = 1e9;
    BOOL Exact = FALSE, Listed = FALSE;

    for (UINT i = 0; i < Modes.Count; ++i)
    {
        const DXGI_MODE_DESC1 &Mode = Modes.Entries[i];
        UINT Delta = Magnitude(static_cast<INT>(Mode.Width * Mode.Height - Area));

        Exact |= Mode.Width == Wanted.Width && Mode.Height == Wanted.Height;
        Listed |= Mode.Width == Found.Width && Mode.Height == Found.Height;
        if (Delta < BestArea)
            BestArea = Delta;
        if (Mode.Width == Found.Width && Mode.Height == Found.Height && Wanted.RefreshRate.Numerator
                && Distance(Rate(Mode.RefreshRate), Rate(Wanted.RefreshRate)) < BestRate)
            BestRate = Distance(Rate(Mode.RefreshRate), Rate(Wanted.RefreshRate));
    }
    ok(Listed, "%s: %ux%u is not a listed mode\n", Name, Found.Width, Found.Height);
    if (Exact)
        ok(Found.Width == Wanted.Width && Found.Height == Wanted.Height, "%s: got %ux%u instead of %ux%u\n",
           Name, Found.Width, Found.Height, Wanted.Width, Wanted.Height);
    else if (Wanted.Width)
        ok(Magnitude(static_cast<INT>(Found.Width * Found.Height - Area)) == BestArea,
           "%s: %ux%u is %u pixels away from %ux%u, the nearest mode %u\n", Name, Found.Width, Found.Height,
           Magnitude(static_cast<INT>(Found.Width * Found.Height - Area)), Wanted.Width, Wanted.Height, BestArea);
    if (Wanted.RefreshRate.Numerator && Wanted.Width)
        ok(Distance(Rate(Found.RefreshRate), Rate(Wanted.RefreshRate)) <= BestRate + 1e-9,
           "%s: refresh rate %u/%u is not the nearest to %u/%u\n", Name, Found.RefreshRate.Numerator,
           Found.RefreshRate.Denominator, Wanted.RefreshRate.Numerator, Wanted.RefreshRate.Denominator);
}

static void TestArguments(IDXGIOutput1 *Output, ID3D11Device *Device, const DXGI_MODE_DESC1 &Listed, HRESULT Valid)
{
    static const UINT Orders[] = {0, 1, 2, 3, 4, ~0u}, Scalings[] = {0, 1, 2, 3, ~0u};
    static const struct
    {
        const char *Name;
        UINT Width, Height, Numerator, Denominator;
        BOOL Valid;
    } Sizes[] =
    {
        {"full", 1, 1, 60, 1, TRUE},
        {"no size", 0, 0, 60, 1, TRUE},
        {"no width", 0, 1, 60, 1, FALSE},
        {"no height", 1, 0, 60, 1, FALSE},
        {"rate 0/0", 1, 1, 0, 0, TRUE},
        {"rate 0/1", 1, 1, 0, 1, TRUE},
        {"rate 0/7", 1, 1, 0, 7, TRUE},
        {"rate 60/0", 1, 1, 60, 0, FALSE},
        {"no size, rate 0/0", 0, 0, 0, 0, TRUE},
        {"no size, rate 60/0", 0, 0, 60, 0, FALSE},
    };
    static const DXGI_FORMAT Formats[] =
    {
        DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM,
        DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8X8_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM,
        DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8G8B8A8_UINT, DXGI_FORMAT_R8G8B8A8_TYPELESS,
        DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_D24_UNORM_S8_UINT, DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_NV12,
        DXGI_FORMAT_B5G6R5_UNORM, static_cast<DXGI_FORMAT>(200),
    };
    DXGI_MODE_DESC1 Mode, Found;
    HRESULT Hr;

    for (UINT WithDevice = 0; WithDevice < 2; ++WithDevice)
    {
        IUnknown *Concerned = WithDevice ? Device : NULL;

        for (UINT i = 0; i < ARRAYSIZE(Sizes); ++i)
        {
            Mode = Listed;
            Mode.Width = Sizes[i].Width ? Listed.Width : 0;
            Mode.Height = Sizes[i].Height ? Listed.Height : 0;
            Mode.RefreshRate.Numerator = Sizes[i].Numerator;
            Mode.RefreshRate.Denominator = Sizes[i].Denominator;
            Hr = Output->FindClosestMatchingMode1(&Mode, &Found, Concerned);
            printf("R size %u sub %s: %#lx\n", WithDevice, Sizes[i].Name, Hr);
            ok(Hr == (Sizes[i].Valid ? Valid : DXGI_ERROR_INVALID_CALL), "device %u, %s: got %#lx\n",
               WithDevice, Sizes[i].Name, Hr);
        }
        for (UINT i = 0; i < ARRAYSIZE(Orders); ++i)
        {
            Mode = Listed;
            Mode.ScanlineOrdering = static_cast<DXGI_MODE_SCANLINE_ORDER>(Orders[i]);
            Hr = Output->FindClosestMatchingMode1(&Mode, &Found, Concerned);
            printf("R order %u sub %u: %#lx\n", WithDevice, Orders[i], Hr);
            ok(Hr == (Orders[i] < 4 ? Valid : DXGI_ERROR_INVALID_CALL), "device %u, scanline order %u: got %#lx\n",
               WithDevice, Orders[i], Hr);
        }
        for (UINT i = 0; i < ARRAYSIZE(Scalings); ++i)
        {
            Mode = Listed;
            Mode.Scaling = static_cast<DXGI_MODE_SCALING>(Scalings[i]);
            Hr = Output->FindClosestMatchingMode1(&Mode, &Found, Concerned);
            printf("R scaling %u sub %u: %#lx, scaling %d\n", WithDevice, Scalings[i], Hr, SUCCEEDED(Hr) ? Found.Scaling : -1);
            ok(Hr == (Scalings[i] < 3 ? Valid : DXGI_ERROR_INVALID_CALL), "device %u, scaling %u: got %#lx\n",
               WithDevice, Scalings[i], Hr);
        }
        for (UINT i = 0; i < ARRAYSIZE(Formats); ++i)
        {
            UINT Count = 0;

            Output->GetDisplayModeList1(Formats[i], 0, &Count, NULL);
            Mode = Listed;
            Mode.Format = Formats[i];
            Hr = Output->FindClosestMatchingMode1(&Mode, &Found, Concerned);
            printf("R format %u sub %u: %#lx, %s modes, format %d\n", WithDevice, Formats[i], Hr,
                   Count ? "some" : "no", SUCCEEDED(Hr) ? Found.Format : -1);
            if (!WithDevice)
                ok(Hr == (!Formats[i] ? DXGI_ERROR_INVALID_CALL : FAILED(Valid) ? Valid : Count ? S_OK : DXGI_ERROR_NOT_FOUND),
                   "format %u with %u modes: got %#lx\n", Formats[i], Count, Hr);
            else
            {
                UINT Support = 0;

                Device->CheckFormatSupport(Formats[i], &Support);
                ok(Hr == (!Formats[i] || (Support & D3D11_FORMAT_SUPPORT_DISPLAY) ? Valid : DXGI_ERROR_INVALID_CALL),
                   "format %u with a device, support %#x: got %#lx\n", Formats[i], Support, Hr);
            }
        }
        Mode = Listed;
        Mode.Stereo = TRUE;
        Hr = Output->FindClosestMatchingMode1(&Mode, &Found, Concerned);
        printf("R stereo %u sub -: %#lx\n", WithDevice, Hr);
        ok(Hr == (FAILED(Valid) ? Valid : DXGI_ERROR_NOT_FOUND), "device %u, stereo: got %#lx\n", WithDevice, Hr);
    }

    Mode = Listed;
    Hr = Output->FindClosestMatchingMode1(&Mode, &Found, Output);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "device output: got %#lx\n", Hr);
    Hr = Output->FindClosestMatchingMode1(NULL, &Found, NULL);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "null mode: got %#lx\n", Hr);
    Hr = Output->FindClosestMatchingMode1(&Mode, NULL, NULL);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "null result: got %#lx\n", Hr);
}

static void TestList(IDXGIOutput1 *Output)
{
    static const UINT Unlisted[] = {0, 27, 30, 41, 45, 71, 85, 88, 93, 103};
    static const UINT Listed[] = {28, 29, 87, 91};
    UINT Count;
    HRESULT Hr;

    for (UINT i = 0; i < ARRAYSIZE(Unlisted); ++i)
    {
        Count = 77;
        Hr = Output->GetDisplayModeList1(static_cast<DXGI_FORMAT>(Unlisted[i]), 0, &Count, NULL);
        ok((Hr == S_OK && !Count) || broken(Hr == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE), "format %u: got %#lx, %u modes\n", Unlisted[i], Hr, Count);
    }
    for (UINT i = 0; i < ARRAYSIZE(Listed); ++i)
    {
        MODES Modes = GetModes(Output, static_cast<DXGI_FORMAT>(Listed[i]), Hr);

        ok(Modes.Count || broken(FAILED(Hr)), "format %u has no modes\n", Listed[i]);
        for (UINT m = 1; m < Modes.Count; ++m)
        {
            const DXGI_MODE_DESC1 &Left = Modes.Entries[m - 1], &Right = Modes.Entries[m];

            ok(Left.Width < Right.Width || (Left.Width == Right.Width && Left.Height <= Right.Height),
               "format %u, mode %u: %ux%u follows %ux%u\n", Listed[i], m, Right.Width, Right.Height, Left.Width, Left.Height);
            ok(memcmp(&Left, &Right, sizeof(Left)) != 0, "format %u, mode %u: %ux%u is listed twice\n", Listed[i], m,
               Right.Width, Right.Height);
        }
        if (Modes.Count > 1)
        {
            DXGI_MODE_DESC1 *Short = static_cast<DXGI_MODE_DESC1 *>(calloc(Modes.Count, sizeof(*Short)));

            Count = Modes.Count - 1;
            Hr = Output->GetDisplayModeList1(static_cast<DXGI_FORMAT>(Listed[i]), DXGI_ENUM_MODES_INTERLACED | DXGI_ENUM_MODES_SCALING, &Count, Short);
            ok(Hr == DXGI_ERROR_MORE_DATA && Count == Modes.Count - 1, "format %u: short list returned %#lx, %u\n", Listed[i], Hr, Count);
            free(Short);
        }
        free(Modes.Entries);
    }
}

static void TestNearest(IDXGIOutput1 *Output, const MODES &Modes)
{
    char Name[96];

    for (UINT i = 0; i < Modes.Count; ++i)
    {
        static const INT Steps[][2] = {{0, 0}, {-1, -1}, {1, 1}, {-1, 1}, {64, -64}, {-200, 0}, {0, 200}, {10000, 0}};

        for (UINT s = 0; s < ARRAYSIZE(Steps); ++s)
        {
            for (UINT r = 0; r < 3; ++r)
            {
                static const UINT Rates[] = {0, 30, 1000};
                DXGI_MODE_DESC1 Wanted = Modes.Entries[i], Found;

                Wanted.Width += Steps[s][0];
                Wanted.Height += Steps[s][1];
                if (r)
                    Wanted.RefreshRate = {Rates[r], 1};
                sprintf(Name, "mode %u step %u rate %u", i, s, r);
                HRESULT Hr = Output->FindClosestMatchingMode1(&Wanted, &Found, NULL);
                ok(Hr == S_OK, "%s: got %#lx\n", Name, Hr);
                if (SUCCEEDED(Hr))
                    CheckNearest(Name, Modes, Wanted, Found);
            }
        }
    }
}

START_TEST(mode_matching)
{
    DXGI_MODE_DESC1 Listed;
    ID3D11Device *Device = NULL;
    IDXGIFactory1 *Factory = NULL;
    IDXGIAdapter1 *Adapter;
    IDXGIOutput *Base = NULL;
    IDXGIOutput1 *Output = NULL;
    HRESULT Hr;

    CREATE_FACTORY1 CreateFactory = reinterpret_cast<CREATE_FACTORY1>(GetProcAddress(LoadLibraryW(L"dxgi.dll"), "CreateDXGIFactory1"));
    PFN_D3D11_CREATE_DEVICE CreateDevice = reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice"));
    ok(CreateFactory && CreateDevice, "missing entry points\n");
    if (!CreateFactory || !CreateDevice)
        return;
    Hr = CreateFactory(IID_IDXGIFactory1, reinterpret_cast<void **>(&Factory));
    ok(Hr == S_OK, "CreateDXGIFactory1 returned %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    for (UINT a = 0; !Base && SUCCEEDED(Factory->EnumAdapters1(a, &Adapter)); ++a)
    {
        if (SUCCEEDED(Adapter->EnumOutputs(0, &Base)))
            CreateDevice(Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, NULL);
        Adapter->Release();
    }
    if (!Base || FAILED(Base->QueryInterface(IID_IDXGIOutput1, reinterpret_cast<void **>(&Output))))
    {
        skip("no output\n");
        if (Base)
            Base->Release();
        Factory->Release();
        return;
    }
    MODES Modes = GetModes(Output, DXGI_FORMAT_R8G8B8A8_UNORM, Hr);
    for (UINT i = 0; i < Modes.Count; ++i)
        printf("mode %u: %ux%u %u/%u order %u scaling %u stereo %u\n", i, Modes.Entries[i].Width, Modes.Entries[i].Height,
               Modes.Entries[i].RefreshRate.Numerator, Modes.Entries[i].RefreshRate.Denominator,
               Modes.Entries[i].ScanlineOrdering, Modes.Entries[i].Scaling, Modes.Entries[i].Stereo);
    ok(Device != NULL, "no device\n");
    if (Device)
    {
        if (Modes.Count)
            Listed = Modes.Entries[0];
        else
            Listed = {1024, 768, {60, 1}, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_MODE_SCANLINE_ORDER_PROGRESSIVE, DXGI_MODE_SCALING_UNSPECIFIED, FALSE};
        TestArguments(Output, Device, Listed, Hr);
        TestList(Output);
        TestNearest(Output, Modes);
    }

    free(Modes.Entries);
    if (Device)
        Device->Release();
    Output->Release();
    Base->Release();
    Factory->Release();
}
