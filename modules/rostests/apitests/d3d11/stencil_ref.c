/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Stencil reference values kept by the output merger
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d10_1.h>
#include <d3d11.h>
#include <wine/test.h>

static const UINT refs[] = { 0x00, 0x7f, 0xff, 0x100, 0x123, 0x1ff, 0xffffffff };

static UINT Expected(UINT Ref)
{
    return Ref & 0xff;
}

static void TestStencilRef11(ID3D11Device *device, ID3D11DeviceContext *context)
{
    D3D11_DEPTH_STENCIL_DESC desc = {0};
    ID3D11DepthStencilState *state = NULL, *got;
    UINT i, ref;
    HRESULT hr;

    desc.DepthEnable = TRUE;
    desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    desc.DepthFunc = D3D11_COMPARISON_LESS;
    desc.StencilEnable = TRUE;
    desc.StencilReadMask = 0xff;
    desc.StencilWriteMask = 0xff;
    desc.FrontFace.StencilFailOp = desc.FrontFace.StencilDepthFailOp = desc.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
    desc.FrontFace.StencilFunc = D3D11_COMPARISON_EQUAL;
    desc.BackFace = desc.FrontFace;
    hr = ID3D11Device_CreateDepthStencilState(device, &desc, &state);
    ok(hr == S_OK, "CreateDepthStencilState: %#lx\n", hr);
    if (!state)
        return;

    for (i = 0; i < ARRAYSIZE(refs); ++i)
    {
        ID3D11DeviceContext_OMSetDepthStencilState(context, state, refs[i]);
        got = NULL;
        ref = 0xdeadbeef;
        ID3D11DeviceContext_OMGetDepthStencilState(context, &got, &ref);
        ok(got == state, "reference %#x: state %p, expected %p\n", refs[i], got, state);
        ok(ref == Expected(refs[i]), "reference %#x read back as %#x\n", refs[i], ref);
        if (got) ID3D11DepthStencilState_Release(got);

        ID3D11DeviceContext_OMSetDepthStencilState(context, NULL, refs[i]);
        got = state;
        ref = 0xdeadbeef;
        ID3D11DeviceContext_OMGetDepthStencilState(context, &got, &ref);
        ok(!got, "reference %#x without a state: state %p\n", refs[i], got);
        ok(ref == Expected(refs[i]), "reference %#x without a state read back as %#x\n", refs[i], ref);
    }
    ID3D11DeviceContext_ClearState(context);
    ref = 0xdeadbeef;
    ID3D11DeviceContext_OMGetDepthStencilState(context, NULL, &ref);
    ok(ref == 0, "reference after ClearState %#x\n", ref);
    ID3D11DepthStencilState_Release(state);
}

static void TestStencilRef10(void)
{
    typedef HRESULT (WINAPI *CREATE10)(IDXGIAdapter *, D3D10_DRIVER_TYPE, HMODULE, UINT, D3D10_FEATURE_LEVEL1, UINT,
            ID3D10Device1 **);
    D3D10_DEPTH_STENCIL_DESC desc = {0};
    ID3D10DepthStencilState *state = NULL, *got;
    ID3D10Device1 *device = NULL;
    CREATE10 create;
    HMODULE module;
    UINT i, ref;
    HRESULT hr;

    module = LoadLibraryW(L"d3d10_1.dll");
    create = module ? (CREATE10)GetProcAddress(module, "D3D10CreateDevice1") : NULL;
    hr = create ? create(NULL, D3D10_DRIVER_TYPE_HARDWARE, NULL, 0, D3D10_FEATURE_LEVEL_10_0, D3D10_1_SDK_VERSION, &device)
            : E_FAIL;
    if (FAILED(hr))
    {
        skip("no Direct3D 10 device: %#lx\n", hr);
        if (module) FreeLibrary(module);
        return;
    }

    desc.DepthEnable = TRUE;
    desc.DepthWriteMask = D3D10_DEPTH_WRITE_MASK_ALL;
    desc.DepthFunc = D3D10_COMPARISON_LESS;
    desc.StencilEnable = TRUE;
    desc.StencilReadMask = 0xff;
    desc.StencilWriteMask = 0xff;
    desc.FrontFace.StencilFailOp = desc.FrontFace.StencilDepthFailOp = desc.FrontFace.StencilPassOp = D3D10_STENCIL_OP_KEEP;
    desc.FrontFace.StencilFunc = D3D10_COMPARISON_EQUAL;
    desc.BackFace = desc.FrontFace;
    hr = ID3D10Device1_CreateDepthStencilState(device, &desc, &state);
    ok(hr == S_OK, "Direct3D 10 CreateDepthStencilState: %#lx\n", hr);
    for (i = 0; state && i < ARRAYSIZE(refs); ++i)
    {
        ID3D10Device1_OMSetDepthStencilState(device, state, refs[i]);
        got = NULL;
        ref = 0xdeadbeef;
        ID3D10Device1_OMGetDepthStencilState(device, &got, &ref);
        ok(got == state, "Direct3D 10 reference %#x: state %p, expected %p\n", refs[i], got, state);
        ok(ref == Expected(refs[i]), "Direct3D 10 reference %#x read back as %#x\n", refs[i], ref);
        if (got) ID3D10DepthStencilState_Release(got);
    }
    ID3D10Device1_ClearState(device);
    if (state) ID3D10DepthStencilState_Release(state);
    ID3D10Device1_Release(device);
    FreeLibrary(module);
}

START_TEST(stencil_ref)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_10_0;
    ID3D11DeviceContext *context = NULL;
    ID3D11Device *device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL, &context);
    if (FAILED(hr))
    {
        skip("no feature level 10_0 device: %#lx\n", hr);
        return;
    }

    TestStencilRef11(device, context);
    ID3D11DeviceContext_Release(context);
    ID3D11Device_Release(device);
    TestStencilRef10();
}
