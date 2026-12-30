/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the SDK version check of the Direct3D 10 entries and the blend descriptions they give back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define COBJMACROS
#define INITGUID
#include <d3d10_1.h>

typedef HRESULT (WINAPI *PFN_CREATE10)(IDXGIAdapter *, D3D10_DRIVER_TYPE, HMODULE, UINT, UINT, ID3D10Device **);
typedef HRESULT (WINAPI *PFN_CREATE10_1)(IDXGIAdapter *, D3D10_DRIVER_TYPE, HMODULE, UINT, D3D10_FEATURE_LEVEL1, UINT, ID3D10Device1 **);

static void TestVersions(PFN_CREATE10 Create, PFN_CREATE10_1 Create1)
{
    static const UINT Bad[] = { 0, 28, 30, D3D10_SDK_VERSION, 33, 0xffffffff };
    ID3D10Device1 *Device1 = NULL;
    ID3D10Device *Device = NULL;
    UINT Index;
    HRESULT hr;

    for (Index = 0; Index < ARRAYSIZE(Bad); Index++)
    {
        Device1 = (ID3D10Device1 *)0xdeadbeef;
        hr = Create1(NULL, D3D10_DRIVER_TYPE_HARDWARE, NULL, 0, D3D10_FEATURE_LEVEL_10_1, Bad[Index], &Device1);
        ok(hr == E_INVALIDARG, "D3D10CreateDevice1 with SDK version %u returned %#lx\n", Bad[Index], hr);
        if (SUCCEEDED(hr))
            ID3D10Device1_Release(Device1);
    }
    hr = Create(NULL, D3D10_DRIVER_TYPE_HARDWARE, NULL, 0, D3D10_1_SDK_VERSION, &Device);
    ok(hr == E_INVALIDARG, "D3D10CreateDevice with the 10.1 SDK version returned %#lx\n", hr);
}

static void TestBlend(ID3D10Device1 *Device)
{
    static const struct { BOOL Enable[8]; UINT8 Mask[8]; UINT Target; } Cases[] =
    {
        { { TRUE }, { 15, 15, 15, 15, 15, 15, 15, 15 }, 0 },
        { { FALSE, TRUE }, { 15, 1 }, 1 },
        { { FALSE, FALSE, TRUE, FALSE, TRUE }, { 15, 1, 2, 3, 4, 5, 6, 7 }, 2 },
        { { FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, TRUE }, { 0 }, 7 },
        { { TRUE, TRUE, TRUE, TRUE, TRUE, TRUE, TRUE, TRUE }, { 8, 8, 8, 8, 8, 8, 8, 8 }, 0 },
        { { FALSE }, { 15, 15, 15, 15, 15, 15, 15, 15 }, ~0u },
        { { FALSE }, { 1, 2 }, ~0u },
    };
    UINT Index, Slot;
    HRESULT hr;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        D3D10_BLEND_DESC Desc = { 0 }, Back;
        D3D10_BLEND_DESC1 Back1;
        ID3D10BlendState *State = NULL;
        ID3D10BlendState1 *State1 = NULL;
        BOOL Enabled = Cases[Index].Target != ~0u;

        CopyMemory(Desc.BlendEnable, Cases[Index].Enable, sizeof(Desc.BlendEnable));
        CopyMemory(Desc.RenderTargetWriteMask, Cases[Index].Mask, sizeof(Desc.RenderTargetWriteMask));
        Desc.SrcBlend = D3D10_BLEND_SRC_ALPHA;
        Desc.DestBlend = D3D10_BLEND_INV_SRC_ALPHA;
        Desc.BlendOp = D3D10_BLEND_OP_SUBTRACT;
        Desc.SrcBlendAlpha = D3D10_BLEND_INV_DEST_ALPHA;
        Desc.DestBlendAlpha = D3D10_BLEND_DEST_ALPHA;
        Desc.BlendOpAlpha = D3D10_BLEND_OP_MAX;
        hr = ID3D10Device1_CreateBlendState(Device, &Desc, &State);
        ok(hr == S_OK, "case %u: CreateBlendState returned %#lx\n", Index, hr);
        if (FAILED(hr))
            continue;
        FillMemory(&Back, sizeof(Back), 0xcc);
        ID3D10BlendState_GetDesc(State, &Back);
        ok(Back.SrcBlend == (Enabled ? D3D10_BLEND_SRC_ALPHA : D3D10_BLEND_ONE) && Back.DestBlend == (Enabled ? D3D10_BLEND_INV_SRC_ALPHA : D3D10_BLEND_ZERO) &&
           Back.BlendOp == (Enabled ? D3D10_BLEND_OP_SUBTRACT : D3D10_BLEND_OP_ADD), "case %u: color %u %u %u\n", Index, Back.SrcBlend, Back.DestBlend, Back.BlendOp);
        ok(Back.SrcBlendAlpha == (Enabled ? D3D10_BLEND_INV_DEST_ALPHA : D3D10_BLEND_ONE) && Back.DestBlendAlpha == (Enabled ? D3D10_BLEND_DEST_ALPHA : D3D10_BLEND_ZERO) &&
           Back.BlendOpAlpha == (Enabled ? D3D10_BLEND_OP_MAX : D3D10_BLEND_OP_ADD), "case %u: alpha %u %u %u\n", Index, Back.SrcBlendAlpha, Back.DestBlendAlpha, Back.BlendOpAlpha);
        for (Slot = 0; Slot < 8; Slot++)
            ok(Back.BlendEnable[Slot] == Desc.BlendEnable[Slot] && Back.RenderTargetWriteMask[Slot] == Desc.RenderTargetWriteMask[Slot],
               "case %u: target %u enable %d mask %#x\n", Index, Slot, Back.BlendEnable[Slot], Back.RenderTargetWriteMask[Slot]);
        hr = ID3D10BlendState_QueryInterface(State, &IID_ID3D10BlendState1, (void **)&State1);
        ok(hr == S_OK, "case %u: no ID3D10BlendState1, %#lx\n", Index, hr);
        if (State1)
        {
            ID3D10BlendState1_GetDesc1(State1, &Back1);
            for (Slot = 0; Slot < 8; Slot++)
            {
                BOOL On = Desc.BlendEnable[Back1.IndependentBlendEnable ? Slot : 0];

                ok(Back1.RenderTarget[Slot].SrcBlend == (On ? D3D10_BLEND_SRC_ALPHA : D3D10_BLEND_ONE),
                   "case %u: GetDesc1 target %u source %u\n", Index, Slot, Back1.RenderTarget[Slot].SrcBlend);
            }
            ID3D10BlendState1_Release(State1);
        }
        ID3D10BlendState_Release(State);
    }
}

START_TEST(d3d10_state)
{
    PFN_CREATE10 Create = (PFN_CREATE10)GetProcAddress(LoadLibraryW(L"d3d10.dll"), "D3D10CreateDevice");
    PFN_CREATE10_1 Create1 = (PFN_CREATE10_1)GetProcAddress(LoadLibraryW(L"d3d10_1.dll"), "D3D10CreateDevice1");
    ID3D10Device1 *Device = NULL;
    HRESULT hr;

    ok(Create && Create1, "a creation entry is missing\n");
    if (!Create || !Create1)
        return;
    TestVersions(Create, Create1);
    hr = Create1(NULL, D3D10_DRIVER_TYPE_HARDWARE, NULL, 0, D3D10_FEATURE_LEVEL_10_1, D3D10_1_SDK_VERSION, &Device);
    ok(hr == S_OK, "D3D10CreateDevice1 returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    TestBlend(Device);
    ID3D10Device1_Release(Device);
}
