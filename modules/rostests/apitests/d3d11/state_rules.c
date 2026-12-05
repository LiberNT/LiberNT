/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Rules of Direct3D 11.1 blend and rasterizer state descriptions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>
#include <wine/test.h>

static void TestBlendState1(ID3D11Device1 *device, BOOL logic_op)
{
    D3D11_BLEND_DESC1 desc = {0}, back;
    ID3D11BlendState1 *state = NULL;
    HRESULT hr;

    desc.RenderTarget[0].LogicOpEnable = TRUE;
    desc.RenderTarget[0].LogicOp = D3D11_LOGIC_OP_XOR;
    desc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    desc.RenderTarget[0].DestBlend = D3D11_BLEND_ZERO;
    desc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    desc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    desc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    desc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    desc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (logic_op)
    {
        hr = ID3D11Device1_CreateBlendState1(device, &desc, &state);
        ok(hr == S_OK, "logic op: %#lx\n", hr);
        if (state)
        {
            ID3D11BlendState1_GetDesc1(state, &back);
            ok(back.RenderTarget[0].LogicOpEnable && back.RenderTarget[0].LogicOp == D3D11_LOGIC_OP_XOR,
               "logic op read back as %d %d\n", back.RenderTarget[0].LogicOpEnable, back.RenderTarget[0].LogicOp);
            ok(back.RenderTarget[1].LogicOp == D3D11_LOGIC_OP_XOR, "second target logic op %d\n",
               back.RenderTarget[1].LogicOp);
            ID3D11BlendState1_Release(state);
        }
    }
    desc.RenderTarget[0].BlendEnable = TRUE;
    hr = ID3D11Device1_CreateBlendState1(device, &desc, NULL);
    ok(hr == E_INVALIDARG, "logic op with blending: %#lx\n", hr);
    state = (ID3D11BlendState1 *)0xdeadbeef;
    hr = ID3D11Device1_CreateBlendState1(device, &desc, &state);
    ok(hr == E_INVALIDARG, "logic op with blending and an output: %#lx\n", hr);
    desc.RenderTarget[0].BlendEnable = FALSE;
    desc.IndependentBlendEnable = TRUE;
    hr = ID3D11Device1_CreateBlendState1(device, &desc, NULL);
    ok(hr == E_INVALIDARG, "logic op with independent blending: %#lx\n", hr);
}

static void TestRasterizerState1(ID3D11Device1 *device)
{
    static const UINT counts[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 15, 17, 32 };
    D3D11_RASTERIZER_DESC1 desc = {0}, back;
    ID3D11RasterizerState1 *state = NULL;
    HRESULT hr;
    UINT i;

    desc.FillMode = D3D11_FILL_SOLID;
    desc.CullMode = D3D11_CULL_BACK;
    desc.DepthClipEnable = TRUE;
    for (i = 0; i < ARRAYSIZE(counts); ++i)
    {
        BOOL valid = counts[i] == 0 || counts[i] == 1 || counts[i] == 4 || counts[i] == 8;

        desc.ForcedSampleCount = counts[i];
        hr = ID3D11Device1_CreateRasterizerState1(device, &desc, NULL);
        ok(hr == (valid ? S_FALSE : E_INVALIDARG), "forced sample count %u: %#lx\n", counts[i], hr);
    }
    desc.ForcedSampleCount = 4;
    hr = ID3D11Device1_CreateRasterizerState1(device, &desc, &state);
    ok(hr == S_OK, "forced sample count 4: %#lx\n", hr);
    if (state)
    {
        ID3D11RasterizerState1_GetDesc1(state, &back);
        ok(back.ForcedSampleCount == 4, "forced sample count read back as %u\n", back.ForcedSampleCount);
        ID3D11RasterizerState1_Release(state);
    }
    desc.MultisampleEnable = TRUE;
    hr = ID3D11Device1_CreateRasterizerState1(device, &desc, NULL);
    ok(hr == S_FALSE, "forced sample count with multisampling: %#lx\n", hr);
}

START_TEST(state_rules)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    D3D11_FEATURE_DATA_D3D11_OPTIONS options = {0};
    ID3D11Device1 *device1 = NULL;
    ID3D11Device *device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("no feature level 11_0 device: %#lx\n", hr);
        return;
    }
    hr = ID3D11Device_QueryInterface(device, &IID_ID3D11Device1, (void **)&device1);
    ok(hr == S_OK, "ID3D11Device1: %#lx\n", hr);
    if (device1)
    {
        hr = ID3D11Device_CheckFeatureSupport(device, D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof(options));
        ok(hr == S_OK, "D3D11_FEATURE_D3D11_OPTIONS: %#lx\n", hr);
        TestBlendState1(device1, options.OutputMergerLogicOp);
        TestRasterizerState1(device1);
        ID3D11Device1_Release(device1);
    }
    ID3D11Device_Release(device);
}
