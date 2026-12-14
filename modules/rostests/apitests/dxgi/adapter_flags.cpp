/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the capability flags and preemption granularity of adapter descriptions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef DXGKDDI_INTERFACE_VERSION
#define DXGKDDI_INTERFACE_VERSION 0x11007
#include <apitest.h>
#include <initguid.h>
#include <dxgi1_6.h>
#include <d3dkmthk.h>

#define LOAD(Type, Name) reinterpret_cast<Type>(reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"gdi32.dll"), Name)))

struct KernelFacts
{
    D3DKMT_DRIVERVERSION Version;
    D3DKMT_ADAPTERTYPE Type;
    D3DKMT_WDDM_1_2_CAPS Caps;
};

static NTSTATUS Query(PFND3DKMT_QUERYADAPTERINFO QueryInfo, D3DKMT_HANDLE Adapter, KMTQUERYADAPTERINFOTYPE Type, void *Data, UINT Size)
{
    D3DKMT_QUERYADAPTERINFO Info = {};

    Info.hAdapter = Adapter;
    Info.Type = Type;
    Info.pPrivateDriverData = Data;
    Info.PrivateDriverDataSize = Size;
    return QueryInfo(&Info);
}

static BOOL GetKernelFacts(LUID Luid, KernelFacts *Facts)
{
    PFND3DKMT_OPENADAPTERFROMLUID OpenAdapter = LOAD(PFND3DKMT_OPENADAPTERFROMLUID, "D3DKMTOpenAdapterFromLuid");
    PFND3DKMT_QUERYADAPTERINFO QueryInfo = LOAD(PFND3DKMT_QUERYADAPTERINFO, "D3DKMTQueryAdapterInfo");
    PFND3DKMT_CLOSEADAPTER CloseAdapter = LOAD(PFND3DKMT_CLOSEADAPTER, "D3DKMTCloseAdapter");
    D3DKMT_OPENADAPTERFROMLUID Open = {};
    D3DKMT_CLOSEADAPTER Close = {};
    BOOL Result;

    ZeroMemory(Facts, sizeof(*Facts));
    Open.AdapterLuid = Luid;
    if (!OpenAdapter || !QueryInfo || !CloseAdapter || OpenAdapter(&Open) < 0)
        return FALSE;
    Result = Query(QueryInfo, Open.hAdapter, KMTQAITYPE_DRIVERVERSION_RENDER, &Facts->Version, sizeof(Facts->Version)) >= 0 &&
             Query(QueryInfo, Open.hAdapter, KMTQAITYPE_ADAPTERTYPE, &Facts->Type, sizeof(Facts->Type)) >= 0 &&
             Query(QueryInfo, Open.hAdapter, KMTQAITYPE_WDDM_1_2_CAPS, &Facts->Caps, sizeof(Facts->Caps)) >= 0;
    Close.hAdapter = Open.hAdapter;
    CloseAdapter(&Close);
    return Result;
}

static UINT Granularity(UINT Kernel)
{
    return Kernel >= 200 && Kernel <= 500 && !(Kernel % 100) ? Kernel / 100 - 1 : 0;
}

START_TEST(adapter_flags)
{
    HRESULT (WINAPI *CreateFactory1)(REFIID, void **) =
        reinterpret_cast<HRESULT (WINAPI *)(REFIID, void **)>(reinterpret_cast<void *>(GetProcAddress(LoadLibraryW(L"dxgi.dll"), "CreateDXGIFactory1")));
    IDXGIFactory4 *Factory = NULL;
    IDXGIAdapter1 *Adapter;
    IDXGIAdapter4 *Adapter4;
    KernelFacts Facts[8];
    DXGI_ADAPTER_DESC3 Desc[8];
    BOOL Known[8] = {}, Old = FALSE, New = FALSE;
    UINT Count = 0, Index;
    HRESULT hr;

    hr = CreateFactory1 ? CreateFactory1(IID_PPV_ARGS(&Factory)) : E_NOTIMPL;
    ok(hr == S_OK, "CreateDXGIFactory1 returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    while (Count < ARRAYSIZE(Desc) && Factory->EnumAdapters1(Count, &Adapter) == S_OK)
    {
        Adapter4 = NULL;
        hr = Adapter->QueryInterface(IID_PPV_ARGS(&Adapter4));
        ok(hr == S_OK, "adapter %u: no IDXGIAdapter4, %#lx\n", Count, hr);
        ZeroMemory(&Desc[Count], sizeof(Desc[Count]));
        if (Adapter4)
        {
            DXGI_ADAPTER_DESC2 Desc2 = {};
            DXGI_ADAPTER_DESC1 Desc1 = {};

            hr = Adapter4->GetDesc3(&Desc[Count]);
            ok(hr == S_OK, "adapter %u: GetDesc3 returned %#lx\n", Count, hr);
            hr = Adapter4->GetDesc2(&Desc2);
            ok(hr == S_OK, "adapter %u: GetDesc2 returned %#lx\n", Count, hr);
            hr = Adapter4->GetDesc1(&Desc1);
            ok(hr == S_OK, "adapter %u: GetDesc1 returned %#lx\n", Count, hr);
            ok(Desc2.Flags == (UINT)(Desc[Count].Flags & 3), "adapter %u: GetDesc2 flags %#x, GetDesc3 flags %#x\n", Count, Desc2.Flags, Desc[Count].Flags);
            ok(Desc1.Flags == (UINT)(Desc[Count].Flags & 3), "adapter %u: GetDesc1 flags %#x, GetDesc3 flags %#x\n", Count, Desc1.Flags, Desc[Count].Flags);
            ok(Desc2.GraphicsPreemptionGranularity == Desc[Count].GraphicsPreemptionGranularity &&
               Desc2.ComputePreemptionGranularity == Desc[Count].ComputePreemptionGranularity, "adapter %u: the preemption granularities differ\n", Count);
            Adapter4->Release();
        }
        Known[Count] = GetKernelFacts(Desc[Count].AdapterLuid, &Facts[Count]);
        ok(Known[Count], "adapter %u: the kernel facts are unavailable\n", Count);
        Adapter->Release();
        Count++;
    }
    ok(Count > 0, "no adapter\n");

    for (Index = 0; Index < Count; Index++)
    {
        if (!Known[Index])
            continue;
        if (Facts[Index].Version >= KMT_DRIVERVERSION_WDDM_2_0)
            New = TRUE;
        else
            Old = TRUE;
    }
    for (Index = 0; Index < Count; Index++)
    {
        UINT Expected = 0, Got = Desc[Index].Flags;

        if (!Known[Index])
            continue;
        trace("adapter %u: %ls version %u type %#x preemption %u/%u flags %#x\n", Index, Desc[Index].Description, Facts[Index].Version,
              Facts[Index].Type.Value, Facts[Index].Caps.PreemptionCaps.GraphicsPreemptionGranularity,
              Facts[Index].Caps.PreemptionCaps.ComputePreemptionGranularity, Got);
        if (Facts[Index].Type.ACGSupported)
            Expected |= DXGI_ADAPTER_FLAG3_ACG_COMPATIBLE;
        if (Facts[Index].Version >= KMT_DRIVERVERSION_WDDM_2_0)
            Expected |= DXGI_ADAPTER_FLAG3_SUPPORT_MONITORED_FENCES;
        if (Facts[Index].Version >= KMT_DRIVERVERSION_WDDM_1_3)
            Expected |= DXGI_ADAPTER_FLAG3_KEYED_MUTEX_CONFORMANCE;
        if (Old && New)
            Expected |= DXGI_ADAPTER_FLAG3_SUPPORT_NON_MONITORED_FENCES;
        ok((Got & ~3u) == Expected, "adapter %u: flags %#x, expected %#x\n", Index, Got & ~3u, Expected);
        ok(Desc[Index].GraphicsPreemptionGranularity == (DXGI_GRAPHICS_PREEMPTION_GRANULARITY)Granularity(Facts[Index].Caps.PreemptionCaps.GraphicsPreemptionGranularity),
           "adapter %u: graphics preemption %u\n", Index, Desc[Index].GraphicsPreemptionGranularity);
        ok(Desc[Index].ComputePreemptionGranularity == (DXGI_COMPUTE_PREEMPTION_GRANULARITY)Granularity(Facts[Index].Caps.PreemptionCaps.ComputePreemptionGranularity),
           "adapter %u: compute preemption %u\n", Index, Desc[Index].ComputePreemptionGranularity);
    }
    Factory->Release();
}
