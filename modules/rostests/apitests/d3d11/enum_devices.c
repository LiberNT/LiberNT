/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that enumerating every adapter, driver type and format creates and releases devices cleanly
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wine/test.h>

static const D3D_FEATURE_LEVEL EnumLevels[] =
{
    D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0,
    D3D_FEATURE_LEVEL_9_3, D3D_FEATURE_LEVEL_9_2, D3D_FEATURE_LEVEL_9_1,
};

static const DXGI_FORMAT EnumFormats[] =
{
    DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM,
    DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R10G10B10A2_UNORM,
};

static ID3D11Device *
EnumCreate(IDXGIAdapter *Adapter, D3D_DRIVER_TYPE Type, D3D_FEATURE_LEVEL *Level)
{
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(Adapter, Type, NULL, 0, EnumLevels, ARRAYSIZE(EnumLevels), D3D11_SDK_VERSION, &Device,
                           Level, &Context);
    if (FAILED(hr))
    {
        ok(Device == NULL, "type %u: a failed creation returned device %p\n", Type, Device);
        return NULL;
    }
    ok(Device != NULL && Context != NULL, "type %u: device %p, context %p\n", Type, Device, Context);
    if (Context)
        ID3D11DeviceContext_Release(Context);
    return Device;
}

static void
EnumCombos(IDXGIAdapter *Adapter, D3D_DRIVER_TYPE Type, BOOL Hardware)
{
    D3D11_FEATURE_DATA_D3D10_X_HARDWARE_OPTIONS Options;
    D3D_FEATURE_LEVEL Level = 0;
    ID3D11Device *Device;
    UINT Format, Count, Quality;
    HRESULT hr;

    Device = EnumCreate(Adapter, Type, &Level);
    if (!Device)
    {
        ok(!Hardware, "the hardware device of the adapter was not created\n");
        return;
    }
    hr = ID3D11Device_CheckFeatureSupport(Device, D3D11_FEATURE_D3D10_X_HARDWARE_OPTIONS, &Options, sizeof(Options));
    ok(hr == S_OK, "type %u: CheckFeatureSupport returned %#lx\n", Type, hr);
    ID3D11Device_Release(Device);

    for (Format = 0; Format < ARRAYSIZE(EnumFormats); ++Format)
    {
        Device = EnumCreate(Adapter, Type, &Level);
        ok(Device != NULL, "type %u format %u: the device was not created again\n", Type, EnumFormats[Format]);
        if (!Device)
            continue;
        for (Count = 1; Count <= D3D11_MAX_MULTISAMPLE_SAMPLE_COUNT; ++Count)
        {
            Quality = 0xdeadbeef;
            hr = ID3D11Device_CheckMultisampleQualityLevels(Device, EnumFormats[Format], Count, &Quality);
            ok(hr == S_OK || hr == E_FAIL || hr == E_INVALIDARG,
               "type %u format %u count %u: CheckMultisampleQualityLevels returned %#lx\n", Type,
               EnumFormats[Format], Count, hr);
            if (Count == 1 && Level >= D3D_FEATURE_LEVEL_10_0)
                ok(hr == S_OK && Quality >= 1, "type %u format %u: one sample has %u quality levels, hr %#lx\n",
                   Type, EnumFormats[Format], Quality, hr);
        }
        ID3D11Device_Release(Device);
    }
}

static void
EnumOutputs(IDXGIAdapter *Adapter)
{
    IDXGIOutput *Output;
    UINT Index, Format, Count;
    HRESULT hr;

    for (Index = 0; IDXGIAdapter_EnumOutputs(Adapter, Index, &Output) == S_OK; ++Index)
    {
        for (Format = 0; Format < ARRAYSIZE(EnumFormats); ++Format)
        {
            DXGI_MODE_DESC *Modes;

            Count = 0;
            hr = IDXGIOutput_GetDisplayModeList(Output, EnumFormats[Format], DXGI_ENUM_MODES_SCALING, &Count, NULL);
            ok(hr == S_OK || hr == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE,
               "output %u format %u: GetDisplayModeList returned %#lx\n", Index, EnumFormats[Format], hr);
            if (FAILED(hr) || !Count)
                continue;
            Modes = HeapAlloc(GetProcessHeap(), 0, Count * sizeof(*Modes));
            if (!Modes)
                continue;
            hr = IDXGIOutput_GetDisplayModeList(Output, EnumFormats[Format], DXGI_ENUM_MODES_SCALING, &Count, Modes);
            ok(hr == S_OK, "output %u format %u: GetDisplayModeList returned %#lx\n", Index, EnumFormats[Format], hr);
            HeapFree(GetProcessHeap(), 0, Modes);
        }
        IDXGIOutput_Release(Output);
    }
}

START_TEST(enum_devices)
{
    IDXGIFactory1 *Factory;
    IDXGIAdapter *Adapter;
    DXGI_ADAPTER_DESC Desc;
    UINT Index;
    HRESULT hr;

    hr = CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&Factory);
    ok(hr == S_OK, "CreateDXGIFactory1 returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    for (Index = 0; IDXGIFactory1_EnumAdapters(Factory, Index, &Adapter) == S_OK; ++Index)
    {
        hr = IDXGIAdapter_GetDesc(Adapter, &Desc);
        ok(hr == S_OK, "adapter %u: GetDesc returned %#lx\n", Index, hr);
        trace("adapter %u: %ls\n", Index, Desc.Description);
        EnumCombos(Adapter, D3D_DRIVER_TYPE_UNKNOWN, TRUE);
        EnumOutputs(Adapter);
        IDXGIAdapter_Release(Adapter);
    }
    ok(Index != 0, "no adapter was enumerated\n");
    EnumCombos(NULL, D3D_DRIVER_TYPE_WARP, FALSE);
    EnumCombos(NULL, D3D_DRIVER_TYPE_REFERENCE, FALSE);
    IDXGIFactory1_Release(Factory);
}
