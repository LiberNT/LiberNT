/*
 * PROJECT:     LiberNT D3DKMT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that an adapter has GPU page tables only if one of its nodes uses them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define MAX_ADAPTERS 16
#define MAX_NODES 64

typedef NTSTATUS (APIENTRY *PFN_ENUM_ADAPTERS2)(D3DKMT_ENUMADAPTERS2 *);
typedef NTSTATUS (APIENTRY *PFN_QUERY_ADAPTER_INFO)(const D3DKMT_QUERYADAPTERINFO *);
typedef NTSTATUS (APIENTRY *PFN_CLOSE_ADAPTER)(const D3DKMT_CLOSEADAPTER *);

static
NTSTATUS
QueryAdapter(PFN_QUERY_ADAPTER_INFO Query, D3DKMT_HANDLE Adapter, KMTQUERYADAPTERINFOTYPE Type, void *Data, UINT Size)
{
    D3DKMT_QUERYADAPTERINFO Info = { 0 };

    Info.hAdapter = Adapter;
    Info.Type = Type;
    Info.pPrivateDriverData = Data;
    Info.PrivateDriverDataSize = Size;
    return Query(&Info);
}

START_TEST(gpummu_caps)
{
    D3DKMT_ADAPTERINFO Adapters[MAX_ADAPTERS];
    D3DKMT_ENUMADAPTERS2 Enum = { 0 };
    PFN_QUERY_ADAPTER_INFO Query;
    PFN_ENUM_ADAPTERS2 EnumAdapters;
    PFN_CLOSE_ADAPTER CloseAdapter;
    ULONG Index, Node, Checked = 0;
    NTSTATUS Status;

    EnumAdapters = (PFN_ENUM_ADAPTERS2)LoadD3DKMTProc("D3DKMTEnumAdapters2");
    Query = (PFN_QUERY_ADAPTER_INFO)LoadD3DKMTProc("D3DKMTQueryAdapterInfo");
    CloseAdapter = (PFN_CLOSE_ADAPTER)LoadD3DKMTProc("D3DKMTCloseAdapter");
    ok(EnumAdapters && Query && CloseAdapter, "a D3DKMT export is missing\n");
    if (!EnumAdapters || !Query || !CloseAdapter)
        return;

    Enum.NumAdapters = ARRAYSIZE(Adapters);
    Enum.pAdapters = Adapters;
    Status = EnumAdapters(&Enum);
    ok(Status == STATUS_SUCCESS, "D3DKMTEnumAdapters2 returned 0x%08lx\n", Status);
    for (Index = 0; NT_SUCCESS(Status) && Index < Enum.NumAdapters; Index++)
    {
        D3DKMT_CLOSEADAPTER Close = { Adapters[Index].hAdapter };
        D3DKMT_WDDM_2_0_CAPS Caps = { 0 };
        D3DKMT_ADAPTERTYPE Type = { 0 };
        BOOLEAN NodeUsesGpuMmu = FALSE;
        NTSTATUS CapsStatus, TypeStatus;

        TypeStatus = QueryAdapter(Query, Adapters[Index].hAdapter, KMTQAITYPE_ADAPTERTYPE, &Type, sizeof(Type));
        ok(TypeStatus == STATUS_SUCCESS, "adapter %lu: ADAPTERTYPE returned 0x%08lx\n", Index, TypeStatus);
        CapsStatus = QueryAdapter(Query, Adapters[Index].hAdapter, KMTQAITYPE_WDDM_2_0_CAPS, &Caps, sizeof(Caps));
        for (Node = 0; Node < MAX_NODES; Node++)
        {
            D3DKMT_NODEMETADATA Metadata = { 0 };

            Metadata.NodeOrdinalAndAdapterIndex = Node;
            if (!NT_SUCCESS(QueryAdapter(Query, Adapters[Index].hAdapter, KMTQAITYPE_NODEMETADATA, &Metadata,
                                         sizeof(Metadata))))
                break;
            if (Metadata.NodeData.GpuMmuSupported)
                NodeUsesGpuMmu = TRUE;
        }
        trace("adapter %lu: render %u, display %u, software %u, GpuMmu %u (0x%08lx), %lu nodes, GpuMmu nodes %u\n", Index,
              Type.RenderSupported, Type.DisplaySupported, Type.SoftwareDevice, Caps.GpuMmuSupported, CapsStatus, Node,
              NodeUsesGpuMmu);
        if (NT_SUCCESS(CapsStatus) && Type.RenderSupported && Node != 0)
        {
            ok(!Caps.GpuMmuSupported == !NodeUsesGpuMmu, "adapter %lu: GpuMmuSupported is %u, the nodes say %u\n", Index,
               Caps.GpuMmuSupported, NodeUsesGpuMmu);
            Checked++;
        }
        CloseAdapter(&Close);
    }
    if (!Checked)
        skip("no render adapter\n");
}
