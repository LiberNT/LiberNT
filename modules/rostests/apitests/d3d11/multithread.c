/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The multithread protection a device starts with
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d10_1.h>
#include <d3d11_4.h>

static void test_d3d10_device(void)
{
    ID3D11DeviceContext *context;
    ID3D11Multithread *d3d11_multithread;
    ID3D10Multithread *multithread;
    ID3D11Device *d3d11_device;
    ID3D10Device1 *device;
    BOOL enabled;
    HRESULT hr;

    hr = D3D10CreateDevice1(NULL, D3D10_DRIVER_TYPE_HARDWARE, NULL, 0, D3D10_FEATURE_LEVEL_10_0, D3D10_1_SDK_VERSION,
                            &device);
    if (FAILED(hr))
    {
        skip("no feature level 10_0 D3D10 device: %#lx\n", hr);
        return;
    }

    hr = ID3D10Device1_QueryInterface(device, &IID_ID3D10Multithread, (void **)&multithread);
    ok(hr == S_OK, "ID3D10Multithread: %#lx\n", hr);
    if (FAILED(hr))
    {
        ID3D10Device1_Release(device);
        return;
    }
    enabled = ID3D10Multithread_GetMultithreadProtected(multithread);
    ok(enabled == TRUE, "the D3D10 device protection is %#x\n", enabled);

    hr = ID3D10Device1_QueryInterface(device, &IID_ID3D11Device, (void **)&d3d11_device);
    ok(hr == S_OK, "ID3D11Device: %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ID3D11Device_GetImmediateContext(d3d11_device, &context);
        hr = ID3D11DeviceContext_QueryInterface(context, &IID_ID3D11Multithread, (void **)&d3d11_multithread);
        ok(hr == S_OK, "ID3D11Multithread: %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            enabled = ID3D11Multithread_GetMultithreadProtected(d3d11_multithread);
            ok(enabled == TRUE, "the D3D11 context protection of the D3D10 device is %#x\n", enabled);

            enabled = ID3D10Multithread_SetMultithreadProtected(multithread, FALSE);
            ok(enabled == TRUE, "the protection was %#x\n", enabled);
            enabled = ID3D11Multithread_GetMultithreadProtected(d3d11_multithread);
            ok(enabled == FALSE, "the D3D11 context protection is %#x after the change\n", enabled);
            ID3D11Multithread_Release(d3d11_multithread);
        }
        ID3D11DeviceContext_Release(context);
        ID3D11Device_Release(d3d11_device);
    }
    ID3D10Multithread_Release(multithread);
    ID3D10Device1_Release(device);
}

static void test_d3d11_device(void)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_10_0;
    ID3D11Multithread *multithread;
    ID3D11DeviceContext *context;
    ID3D11Device *device;
    BOOL enabled;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL,
                           &context);
    if (FAILED(hr))
    {
        skip("no feature level 10_0 D3D11 device: %#lx\n", hr);
        return;
    }

    hr = ID3D11DeviceContext_QueryInterface(context, &IID_ID3D11Multithread, (void **)&multithread);
    ok(hr == S_OK, "ID3D11Multithread: %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        enabled = ID3D11Multithread_GetMultithreadProtected(multithread);
        ok(enabled == FALSE, "the D3D11 context protection is %#x\n", enabled);
        ID3D11Multithread_Release(multithread);
    }
    ID3D11DeviceContext_Release(context);
    ID3D11Device_Release(device);
}

START_TEST(multithread)
{
    test_d3d10_device();
    test_d3d11_device();
}
