/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the ranges the constant buffer slots report
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <d3d11_1.h>

#define STAGES 6u
#define KEPT 0xababababu

typedef void (STDMETHODCALLTYPE ID3D11DeviceContext1::*SET_PLAIN)(UINT, UINT, ID3D11Buffer *const *);
typedef void (STDMETHODCALLTYPE ID3D11DeviceContext1::*SET_RANGED)(UINT, UINT, ID3D11Buffer *const *, const UINT *, const UINT *);
typedef void (STDMETHODCALLTYPE ID3D11DeviceContext1::*GET_RANGED)(UINT, UINT, ID3D11Buffer **, UINT *, UINT *);

static const struct
{
    const char *Name;
    SET_PLAIN Set;
    SET_RANGED SetRanged;
    GET_RANGED Get;
} Stages[STAGES] = {
    { "vertex", &ID3D11DeviceContext1::VSSetConstantBuffers, &ID3D11DeviceContext1::VSSetConstantBuffers1, &ID3D11DeviceContext1::VSGetConstantBuffers1 },
    { "hull", &ID3D11DeviceContext1::HSSetConstantBuffers, &ID3D11DeviceContext1::HSSetConstantBuffers1, &ID3D11DeviceContext1::HSGetConstantBuffers1 },
    { "domain", &ID3D11DeviceContext1::DSSetConstantBuffers, &ID3D11DeviceContext1::DSSetConstantBuffers1, &ID3D11DeviceContext1::DSGetConstantBuffers1 },
    { "geometry", &ID3D11DeviceContext1::GSSetConstantBuffers, &ID3D11DeviceContext1::GSSetConstantBuffers1, &ID3D11DeviceContext1::GSGetConstantBuffers1 },
    { "pixel", &ID3D11DeviceContext1::PSSetConstantBuffers, &ID3D11DeviceContext1::PSSetConstantBuffers1, &ID3D11DeviceContext1::PSGetConstantBuffers1 },
    { "compute", &ID3D11DeviceContext1::CSSetConstantBuffers, &ID3D11DeviceContext1::CSSetConstantBuffers1, &ID3D11DeviceContext1::CSGetConstantBuffers1 },
};

/* A slot without a buffer reports the whole range, whatever was asked for with it. */
static void Report(ID3D11DeviceContext1 *Context, UINT Stage, const char *When, ID3D11Buffer *const *Wanted, const UINT *WantedFirst, const UINT *WantedCounts)
{
    ID3D11Buffer *Got[3] = {};
    UINT First[3] = { KEPT, KEPT, KEPT }, Counts[3] = { KEPT, KEPT, KEPT };

    (Context->*Stages[Stage].Get)(2, 3, Got, First, Counts);
    for (UINT Slot = 0; Slot < 3; Slot++)
    {
        const UINT From = Wanted[Slot] && WantedFirst ? WantedFirst[Slot] : 0, Count = Wanted[Slot] && WantedCounts ? WantedCounts[Slot] : 4096;

        ok(Got[Slot] == Wanted[Slot] && First[Slot] == From && Counts[Slot] == Count, "%s, %s, %s, slot %u: %p, %u constants at %u, expected %p, %u at %u\n",
           Context->GetType() == D3D11_DEVICE_CONTEXT_DEFERRED ? "deferred" : "immediate", Stages[Stage].Name, When, Slot, Got[Slot], Counts[Slot], First[Slot], Wanted[Slot], Count, From);
        if (Got[Slot])
            Got[Slot]->Release();
    }
}

static void Check(ID3D11DeviceContext1 *Context, UINT Stage, ID3D11Buffer *const *Buffers)
{
    const SET_PLAIN Set = Stages[Stage].Set;
    const SET_RANGED SetRanged = Stages[Stage].SetRanged;
    ID3D11Buffer *const All[] = { Buffers[0], Buffers[1], Buffers[0] }, *const None[3] = {}, *const Some[] = { Buffers[0], NULL, Buffers[1] };
    const UINT First[] = { 16, 0, 4096 }, Counts[] = { 32, 4096, 48 }, Zero[3] = {};
    ID3D11Buffer *Past[3] = {};
    UINT Firsts[3] = { KEPT, KEPT, KEPT }, Count = KEPT;

    Context->ClearState();
    Report(Context, Stage, "cleared", None, NULL, NULL);
    (Context->*Set)(2, 3, All);
    Report(Context, Stage, "plain", All, NULL, NULL);
    (Context->*Set)(2, 3, None);
    Report(Context, Stage, "plain nothing", None, NULL, NULL);
    (Context->*SetRanged)(2, 3, All, First, Counts);
    Report(Context, Stage, "ranged", All, First, Counts);
    (Context->*SetRanged)(2, 3, None, First, Counts);
    Report(Context, Stage, "ranged nothing", None, NULL, NULL);
    (Context->*SetRanged)(2, 3, Some, First, Counts);
    Report(Context, Stage, "ranged some", Some, First, Counts);
    (Context->*SetRanged)(2, 3, All, Zero, Zero);
    Report(Context, Stage, "empty", All, Zero, Zero);
    (Context->*SetRanged)(2, 3, All, First, Counts);
    (Context->*Set)(2, 3, All);
    Report(Context, Stage, "plain after ranged", All, NULL, NULL);
    (Context->*SetRanged)(2, 3, All, First, Counts);
    (Context->*Set)(2, 3, None);
    Report(Context, Stage, "plain nothing after ranged", None, NULL, NULL);
    (Context->*SetRanged)(2, 3, All, NULL, NULL);
    Report(Context, Stage, "ranged without ranges", All, NULL, NULL);
    (Context->*SetRanged)(2, 3, None, NULL, NULL);
    Report(Context, Stage, "ranged nothing without ranges", None, NULL, NULL);
    (Context->*SetRanged)(2, 3, All, First, Counts);
    Context->ClearState();
    Report(Context, Stage, "cleared after ranged", None, NULL, NULL);
    (Context->*Stages[Stage].Get)(12, 3, Past, Firsts, NULL);
    (Context->*Stages[Stage].Get)(14, 1, Past, NULL, &Count);
    for (UINT Slot = 0; Slot < 3; Slot++)
        ok(Firsts[Slot] == 0 && !Past[Slot], "%s: slot %u up to one past the last: %p, %#x\n", Stages[Stage].Name, Slot, Past[Slot], Firsts[Slot]);
    ok(Count == 4096, "%s: one past the last slot: %#x\n", Stages[Stage].Name, Count);
}

START_TEST(cb_getters)
{
    const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_1;
    D3D11_BUFFER_DESC Desc = { 65536 * 2, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER };
    ID3D11DeviceContext1 *Contexts[2] = {};
    ID3D11DeviceContext *Immediate = NULL;
    ID3D11Buffer *Buffers[2] = {};
    ID3D11Device1 *Device1 = NULL;
    ID3D11Device *Device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Immediate);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Immediate);
    if (FAILED(hr))
    {
        skip("no Direct3D 11.1 device, %#lx\n", hr);
        return;
    }
    hr = Immediate->QueryInterface(IID_ID3D11DeviceContext1, (void **)&Contexts[0]);
    ok(hr == S_OK, "context: %#lx\n", hr);
    hr = Device->QueryInterface(IID_ID3D11Device1, (void **)&Device1);
    ok(hr == S_OK, "device: %#lx\n", hr);
    hr = Device1->CreateDeferredContext1(0, &Contexts[1]);
    ok(hr == S_OK, "deferred context: %#lx\n", hr);
    hr = Device->CreateBuffer(&Desc, NULL, &Buffers[0]);
    ok(hr == S_OK, "large buffer: %#lx\n", hr);
    Desc.ByteWidth = 256;
    hr = Device->CreateBuffer(&Desc, NULL, &Buffers[1]);
    ok(hr == S_OK, "small buffer: %#lx\n", hr);
    for (UINT Context = 0; Context < ARRAYSIZE(Contexts); Context++)
        for (UINT Stage = 0; Contexts[Context] && Stage < STAGES; Stage++)
            Check(Contexts[Context], Stage, Buffers);
    IUnknown *const Objects[] = { Buffers[0], Buffers[1], Contexts[1], Contexts[0], Immediate, Device1, Device };

    for (UINT Index = 0; Index < ARRAYSIZE(Objects); Index++)
        if (Objects[Index])
            Objects[Index]->Release();
}
