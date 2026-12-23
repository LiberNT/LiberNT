/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a user-mode driver can offer memory whatever it leaves in the reserved offer flags
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <d3dumddi.h>

typedef HRESULT (WINAPI *PFN_CREATE_CALLBACKS)(D3DKMT_HANDLE Adapter, D3DKMT_HANDLE Device, D3DDDI_DEVICECALLBACKS *Callbacks, HANDLE *Runtime);
typedef HRESULT (WINAPI *PFN_DESTROY_CALLBACKS)(HANDLE Runtime);

static const UINT Flags[] = { 0, 1, 2, 0x80000000, 0xFFFFFFFE, 0xFFFFFFFF };

static void TestFlags(const D3DDDI_DEVICECALLBACKS *Callbacks, HANDLE Runtime, D3DKMT_HANDLE Allocation, D3DKMT_HANDLE Queue)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Flags); ++Index)
    {
        D3DDDI_RECLAIM_RESULT Result = (D3DDDI_RECLAIM_RESULT)0x55;
        D3DDDICB_RECLAIMALLOCATIONS3 Reclaim = {0};
        D3DDDICB_OFFERALLOCATIONS2 Offer = {0};
        HRESULT Hr;

        Offer.HandleList = &Allocation;
        Offer.NumAllocations = 1;
        Offer.Priority = D3DDDI_OFFER_PRIORITY_NORMAL;
        Offer.Flags.Value = Flags[Index];
        Hr = Callbacks->pfnOfferAllocations2Cb(Runtime, &Offer);
        ok(Hr == S_OK, "flags %#x: offer %#lx\n", Flags[Index], Hr);
        Reclaim.PagingQueue = Queue;
        Reclaim.HandleList = &Allocation;
        Reclaim.NumAllocations = 1;
        Reclaim.pResults = &Result;
        Hr = Callbacks->pfnReclaimAllocations3Cb(Runtime, &Reclaim);
        ok(SUCCEEDED(Hr), "flags %#x: reclaim %#lx\n", Flags[Index], Hr);
        ok(Result == D3DDDI_RECLAIM_RESULT_OK, "flags %#x: result %#x\n", Flags[Index], Result);
    }
}

static void TestDevice(const D3DDDI_DEVICECALLBACKS *Callbacks, HANDLE Runtime)
{
    ULONG_PTR Cookie = 0;
    HANDLE Resource = &Cookie;
    D3DDDICB_CREATEPAGINGQUEUE Queue = {0};
    D3DDDI_DESTROYPAGINGQUEUE DestroyQueue = {0};
    D3DDDI_ALLOCATIONINFO Info = {0};
    D3DDDICB_ALLOCATE Allocate = {0};
    D3DDDICB_DEALLOCATE Deallocate = {0};
    HRESULT Hr;

    Queue.Priority = D3DDDI_PAGINGQUEUE_PRIORITY_NORMAL;
    Hr = Callbacks->pfnCreatePagingQueueCb(Runtime, &Queue);
    ok(Hr == S_OK, "pfnCreatePagingQueueCb: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    Allocate.hResource = Resource;
    Allocate.NumAllocations = 1;
    Allocate.pAllocationInfo = &Info;
    Hr = Callbacks->pfnAllocateCb(Runtime, &Allocate);
    if (SUCCEEDED(Hr))
    {
        TestFlags(Callbacks, Runtime, Info.hAllocation, Queue.hPagingQueue);
        Deallocate.hResource = Resource;
        Hr = Callbacks->pfnDeallocateCb(Runtime, &Deallocate);
        ok(Hr == S_OK, "pfnDeallocateCb: %#lx\n", Hr);
    }
    else
    {
        skip("the driver refuses an allocation without its private data: %#lx\n", Hr);
    }
    DestroyQueue.hPagingQueue = Queue.hPagingQueue;
    Hr = Callbacks->pfnDestroyPagingQueueCb(Runtime, &DestroyQueue);
    ok(Hr == S_OK, "pfnDestroyPagingQueueCb: %#lx\n", Hr);
}

START_TEST(offer_flags)
{
    D3DDDI_DEVICECALLBACKS Callbacks = {0};
    PFN_DESTROY_CALLBACKS Destroy;
    PFN_CREATE_CALLBACKS Create;
    D3DKMT_HANDLE Adapter, Device;
    HANDLE Runtime = NULL;
    HMODULE Library;
    HRESULT Hr;

    Library = LoadLibraryW(L"d3dumdrt.dll");
    if (!Library)
    {
        skip("no d3dumdrt.dll: %lu\n", GetLastError());
        return;
    }
    Create = (PFN_CREATE_CALLBACKS)GetProcAddress(Library, "D3DUmdRtCreateDeviceCallbacks");
    Destroy = (PFN_DESTROY_CALLBACKS)GetProcAddress(Library, "D3DUmdRtDestroyDeviceCallbacks");
    ok(Create && Destroy, "missing exports\n");
    Adapter = OpenAdapterFromDisplay1();
    Device = Adapter ? CreateTestDevice(Adapter) : 0;
    ok(Device != 0, "no device\n");
    if (Create && Destroy && Device)
    {
        Hr = Create(Adapter, Device, &Callbacks, &Runtime);
        ok(Hr == S_OK, "D3DUmdRtCreateDeviceCallbacks: %#lx\n", Hr);
        if (SUCCEEDED(Hr))
        {
            TestDevice(&Callbacks, Runtime);
            Hr = Destroy(Runtime);
            ok(Hr == S_OK, "D3DUmdRtDestroyDeviceCallbacks: %#lx\n", Hr);
        }
    }
    if (Device)
        DestroyTestDevice(Device);
    if (Adapter)
        CloseAdapter(Adapter);
    FreeLibrary(Library);
}
