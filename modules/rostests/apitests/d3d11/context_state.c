/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the device interfaces a device context state can emulate
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d3d11_4.h>
#include <d3d10_1.h>

static const D3D_FEATURE_LEVEL Levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };

static void TestEmulatedLevels(ID3D11Device1 *Device, REFIID Iid, const char *Name, const D3D_FEATURE_LEVEL *Requested,
                               UINT Count, D3D_FEATURE_LEVEL Expected)
{
    ID3DDeviceContextState *State = (ID3DDeviceContextState *)0xdeadbeef;
    D3D_FEATURE_LEVEL Chosen = (D3D_FEATURE_LEVEL)0xc0de0000;
    HRESULT hr;

    hr = ID3D11Device1_CreateDeviceContextState(Device, 0, Requested, Count, D3D11_SDK_VERSION, Iid, &Chosen, NULL);
    ok(hr == (Expected ? S_FALSE : E_INVALIDARG), "%s %#x: validation returned %#lx\n", Name, Requested[0], hr);
    ok(Chosen == Expected, "%s %#x: validation chose level %#x\n", Name, Requested[0], Chosen);

    Chosen = (D3D_FEATURE_LEVEL)0xc0de0000;
    hr = ID3D11Device1_CreateDeviceContextState(Device, 0, Requested, Count, D3D11_SDK_VERSION, Iid, &Chosen, &State);
    ok(hr == (Expected ? S_OK : E_INVALIDARG), "%s %#x: creation returned %#lx\n", Name, Requested[0], hr);
    ok(Chosen == Expected, "%s %#x: creation chose level %#x\n", Name, Requested[0], Chosen);
    ok(Expected ? State != NULL : State == NULL, "%s %#x: creation returned state %p\n", Name, Requested[0], State);
    if (SUCCEEDED(hr) && State)
        ID3DDeviceContextState_Release(State);
}

static void TestEmulated(ID3D11Device1 *Device, REFIID Iid, const char *Name, BOOL Valid)
{
    TestEmulatedLevels(Device, Iid, Name, Levels, ARRAYSIZE(Levels), Valid ? D3D_FEATURE_LEVEL_11_1 : 0);
}

static void TestD3D10Emulated(ID3D11Device1 *Device, REFIID Iid, const char *Name)
{
    static const D3D_FEATURE_LEVEL Level10_1[] = { D3D_FEATURE_LEVEL_10_1 };
    static const D3D_FEATURE_LEVEL Level10_0[] = { D3D_FEATURE_LEVEL_10_0 };
    static const D3D_FEATURE_LEVEL Level11Then10[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1 };
    static const D3D_FEATURE_LEVEL Level9_3[] = { D3D_FEATURE_LEVEL_9_3 };

    TestEmulatedLevels(Device, Iid, Name, Levels, ARRAYSIZE(Levels), 0);
    TestEmulatedLevels(Device, Iid, Name, Level10_1, ARRAYSIZE(Level10_1), D3D_FEATURE_LEVEL_10_1);
    TestEmulatedLevels(Device, Iid, Name, Level10_0, ARRAYSIZE(Level10_0), D3D_FEATURE_LEVEL_10_0);
    TestEmulatedLevels(Device, Iid, Name, Level11Then10, ARRAYSIZE(Level11Then10), D3D_FEATURE_LEVEL_10_1);
    TestEmulatedLevels(Device, Iid, Name, Level9_3, ARRAYSIZE(Level9_3), D3D_FEATURE_LEVEL_9_3);
}

static void TestSwapEmulated(ID3D11Device1 *Device, REFIID Iid, const char *Name)
{
    ID3D11DeviceContext1 *Context = NULL;
    ID3DDeviceContextState *State = NULL, *Previous = NULL, *Returned = NULL;
    HRESULT hr;

    hr = ID3D11Device1_CreateDeviceContextState(Device, 0, Levels, ARRAYSIZE(Levels), D3D11_SDK_VERSION, Iid,
                                                NULL, &State);
    ok(hr == S_OK && State != NULL, "%s: creation returned %#lx, state %p\n", Name, hr, State);
    if (FAILED(hr) || !State)
        return;
    ID3D11Device1_GetImmediateContext1(Device, &Context);
    ID3D11DeviceContext1_SwapDeviceContextState(Context, State, &Previous);
    ok(Previous != NULL, "%s: swap returned no previous state\n", Name);
    ID3D11DeviceContext1_SwapDeviceContextState(Context, Previous, &Returned);
    ok(Returned == State, "%s: swap back returned %p, expected %p\n", Name, Returned, State);
    if (Returned)
        ID3DDeviceContextState_Release(Returned);
    if (Previous)
        ID3DDeviceContextState_Release(Previous);
    ID3DDeviceContextState_Release(State);
    ID3D11DeviceContext1_Release(Context);
}

START_TEST(context_state)
{
    ID3D11Device *Device = NULL;
    ID3D11Device1 *Device1 = NULL;
    D3D_FEATURE_LEVEL Level = 0;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, Levels, ARRAYSIZE(Levels), D3D11_SDK_VERSION,
                           &Device, &Level, NULL);
    if (hr == DXGI_ERROR_UNSUPPORTED)
    {
        skip("no WARP device on this build\n");
        return;
    }
    ok(hr == S_OK, "D3D11CreateDevice returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    ok(Level == D3D_FEATURE_LEVEL_11_1, "Device feature level %#x\n", Level);
    hr = ID3D11Device_QueryInterface(Device, &IID_ID3D11Device1, (void **)&Device1);
    ok(hr == S_OK, "QueryInterface(ID3D11Device1) returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        TestD3D10Emulated(Device1, &IID_ID3D10Device, "ID3D10Device");
        TestD3D10Emulated(Device1, &IID_ID3D10Device1, "ID3D10Device1");
        TestEmulated(Device1, &IID_ID3D11Device, "ID3D11Device", TRUE);
        TestEmulated(Device1, &IID_ID3D11Device1, "ID3D11Device1", TRUE);
        TestEmulated(Device1, &IID_ID3D11Device2, "ID3D11Device2", TRUE);
        TestEmulated(Device1, &IID_ID3D11Device3, "ID3D11Device3", TRUE);
        TestEmulated(Device1, &IID_ID3D11Device4, "ID3D11Device4", TRUE);
        TestEmulated(Device1, &IID_ID3D11Device5, "ID3D11Device5", TRUE);
        TestEmulated(Device1, &IID_IUnknown, "IUnknown", FALSE);
        TestEmulated(Device1, &IID_ID3D11DeviceContext, "ID3D11DeviceContext", FALSE);
        TestEmulated(Device1, &IID_IDXGIDevice, "IDXGIDevice", FALSE);
        TestSwapEmulated(Device1, &IID_ID3D11Device5, "ID3D11Device5");
        TestSwapEmulated(Device1, &IID_ID3D11Device3, "ID3D11Device3");
        ID3D11Device1_Release(Device1);
    }
    ID3D11Device_Release(Device);
}
