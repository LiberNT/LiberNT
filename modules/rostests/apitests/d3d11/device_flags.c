/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that devices report the flags they were created with
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d11.h>
#include <d3d10_1.h>

static void TestD3D11Flags(UINT Flags)
{
    ID3D11Device *Device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, Flags, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, NULL);
    ok(hr == S_OK, "flags %#x: D3D11CreateDevice returned %#lx\n", Flags, hr);
    if (FAILED(hr))
        return;
    ok(ID3D11Device_GetCreationFlags(Device) == Flags, "flags %#x: GetCreationFlags returned %#x\n", Flags,
       ID3D11Device_GetCreationFlags(Device));
    ID3D11Device_Release(Device);
}

static void TestD3D10Flags(UINT Flags)
{
    ID3D10Device1 *Device = NULL;
    HRESULT hr;

    hr = D3D10CreateDevice1(NULL, D3D10_DRIVER_TYPE_WARP, NULL, Flags, D3D10_FEATURE_LEVEL_10_0, D3D10_1_SDK_VERSION,
                            &Device);
    ok(hr == S_OK, "flags %#x: D3D10CreateDevice1 returned %#lx\n", Flags, hr);
    if (FAILED(hr))
        return;
    ok(ID3D10Device1_GetCreationFlags(Device) == Flags, "flags %#x: GetCreationFlags returned %#x\n", Flags,
       ID3D10Device1_GetCreationFlags(Device));
    ID3D10Device1_Release(Device);
}

START_TEST(device_flags)
{
    TestD3D11Flags(0);
    TestD3D11Flags(D3D11_CREATE_DEVICE_BGRA_SUPPORT);
    TestD3D11Flags(D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS);
    TestD3D11Flags(D3D11_CREATE_DEVICE_SINGLETHREADED | D3D11_CREATE_DEVICE_BGRA_SUPPORT);
    TestD3D10Flags(D3D10_CREATE_DEVICE_BGRA_SUPPORT);
    TestD3D10Flags(D3D10_CREATE_DEVICE_SINGLETHREADED | D3D10_CREATE_DEVICE_BGRA_SUPPORT);
}
