/*
 * PROJECT:     LiberNT D3DKMT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     WDDM 2.0 GPU virtual addressing tests
 *              (Reserve / Map / Free / Update GpuVirtualAddress)
 * COPYRIGHT:   Copyright 2026 LiberNT WDDM Team
 *
 * GPU virtual addressing is the defining WDDM 2.0 feature: each device owns a
 * per-process GPU virtual address space, into which allocations are mapped at
 * explicit virtual addresses (rather than being patched at submit time as in
 * WDDM 1.x). Address ranges are reserved, allocations mapped/unmapped, and
 * ranges freed, all synchronized through a paging queue.
 *
 * Reference: Microsoft "D3DKMTReserveGpuVirtualAddress",
 *            "D3DKMTMapGpuVirtualAddress", "D3DKMTFreeGpuVirtualAddress",
 *            "D3DKMTUpdateGpuVirtualAddress", "GPU virtual addressing (WDDMv2)".
 *
 * Positively exercising the mapping path needs a render-capable device, a
 * paging queue and real allocations; here we validate the portable contract
 * (NULL refused, bogus handles fail).
 */

#include "precomp.h"

/* ---- NULL-argument contract ---- */
static void Test_ReserveGpuVa_NullArg(void)
{
    LOADFN(PFND3DKMT_RESERVEGPUVIRTUALADDRESS, p, "D3DKMTReserveGpuVirtualAddress");
    EXPECT_NULL_REJECTED(p, "D3DKMTReserveGpuVirtualAddress");
}

static void Test_MapGpuVa_NullArg(void)
{
    LOADFN(PFND3DKMT_MAPGPUVIRTUALADDRESS, p, "D3DKMTMapGpuVirtualAddress");
    EXPECT_NULL_REJECTED(p, "D3DKMTMapGpuVirtualAddress");
}

static void Test_FreeGpuVa_NullArg(void)
{
    LOADFN(PFND3DKMT_FREEGPUVIRTUALADDRESS, p, "D3DKMTFreeGpuVirtualAddress");
    EXPECT_NULL_REJECTED(p, "D3DKMTFreeGpuVirtualAddress");
}

static void Test_UpdateGpuVa_NullArg(void)
{
    LOADFN(PFND3DKMT_UPDATEGPUVIRTUALADDRESS, p, "D3DKMTUpdateGpuVirtualAddress");
    EXPECT_NULL_REJECTED(p, "D3DKMTUpdateGpuVirtualAddress");
}

/* ---- Reserve with a bogus adapter handle must fail ---- */
static void Test_ReserveGpuVa_BadHandle(void)
{
    D3DDDI_RESERVEGPUVIRTUALADDRESS rsv;
    NTSTATUS Status;

    LOADFN(PFND3DKMT_RESERVEGPUVIRTUALADDRESS, p, "D3DKMTReserveGpuVirtualAddress");

    memset(&rsv, 0, sizeof(rsv));
    rsv.hAdapter = (D3DKMT_HANDLE)0xDEAD3001;   /* M2 form: reserve against an adapter */
    rsv.Size = 0x10000;                         /* 64 KiB */

    Status = p(&rsv);
    ok_failed(Status,
       "ReserveGpuVirtualAddress with a bogus adapter should fail, got 0x%08lX\n",
       (long)Status);
}

/* ---- End-to-end GpuMmu cycle: reserve, map into the reservation, map at
 * a kernel-chosen address, free both.  Skips wherever a stage is not
 * supported (physical-mode adapters, native drivers without runtime-private
 * allocations), so the test stays portable. ---- */
static void Test_GpuVa_MapCycle(void)
{
    D3DKMT_HANDLE hAdapter, hDevice;
    D3DKMT_CREATEPAGINGQUEUE cpq;
    D3DDDI_DESTROYPAGINGQUEUE dpq;
    D3DKMT_CREATEALLOCATION ca;
    D3DDDI_ALLOCATIONINFO ai;
    D3DKMT_DESTROYALLOCATION da;
    D3DDDI_RESERVEGPUVIRTUALADDRESS rsv;
    D3DDDI_MAPGPUVIRTUALADDRESS map;
    D3DKMT_FREEGPUVIRTUALADDRESS fre;
    D3DKMT_HANDLE hAlloc;
    D3DGPU_VIRTUAL_ADDRESS FreshVa = 0;
    NTSTATUS Status;

    LOADFN(PFND3DKMT_CREATEPAGINGQUEUE, pCreateQueue, "D3DKMTCreatePagingQueue");
    LOADFN(PFND3DKMT_DESTROYPAGINGQUEUE, pDestroyQueue, "D3DKMTDestroyPagingQueue");
    LOADFN(PFND3DKMT_CREATEALLOCATION, pCreateAlloc, "D3DKMTCreateAllocation");
    LOADFN(PFND3DKMT_DESTROYALLOCATION, pDestroyAlloc, "D3DKMTDestroyAllocation");
    LOADFN(PFND3DKMT_RESERVEGPUVIRTUALADDRESS, pReserve, "D3DKMTReserveGpuVirtualAddress");
    LOADFN(PFND3DKMT_MAPGPUVIRTUALADDRESS, pMap, "D3DKMTMapGpuVirtualAddress");
    LOADFN(PFND3DKMT_FREEGPUVIRTUALADDRESS, pFree, "D3DKMTFreeGpuVirtualAddress");

    hAdapter = OpenRenderAdapter();
    if (!hAdapter) { skip("No render-capable adapter\n"); return; }
    hDevice = CreateTestDevice(hAdapter);
    if (!hDevice) { skip("CreateDevice failed\n"); CloseAdapter(hAdapter); return; }

    memset(&cpq, 0, sizeof(cpq));
    cpq.hDevice = hDevice;
    cpq.Priority = D3DDDI_PAGINGQUEUE_PRIORITY_NORMAL;
    Status = pCreateQueue(&cpq);
    if (!NT_SUCCESS(Status) || cpq.hPagingQueue == 0) { skip("CreatePagingQueue not supported (0x%08lX)\n", (long)Status); goto cleanup_device; }

    memset(&ai, 0, sizeof(ai));
    memset(&ca, 0, sizeof(ca));
    ca.hDevice = hDevice;
    ca.NumAllocations = 1;
    ca.pAllocationInfo = &ai;
    Status = pCreateAlloc(&ca);
    if (!NT_SUCCESS(Status) || ai.hAllocation == 0) { skip("Runtime-private CreateAllocation refused (0x%08lX)\n", (long)Status); goto cleanup_queue; }
    hAlloc = ai.hAllocation;

    memset(&rsv, 0, sizeof(rsv));
    rsv.hPagingQueue = cpq.hPagingQueue;
    rsv.Size = 0x10000;
    Status = pReserve(&rsv);
    if (!NT_SUCCESS(Status)) { skip("ReserveGpuVirtualAddress not supported (0x%08lX)\n", (long)Status); goto cleanup_alloc; }
    ok(rsv.VirtualAddress != 0, "Reserve returned a zero GPU VA\n");

    memset(&map, 0, sizeof(map));
    map.hPagingQueue = cpq.hPagingQueue;
    map.BaseAddress = rsv.VirtualAddress;
    map.hAllocation = hAlloc;
    map.OffsetInPages = 0;
    map.SizeInPages = 1;
    map.Protection.Write = 1;
    Status = pMap(&map);
    if (Status == STATUS_NOT_SUPPORTED)
    {
        skip("MapGpuVirtualAddress not supported on this adapter\n");
        goto cleanup_reservation;
    }
    ok_succeeded(Status, "Map into the reservation failed 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
    {
        ok(map.VirtualAddress == rsv.VirtualAddress,
           "Map honored base 0x%I64x but returned 0x%I64x\n",
           rsv.VirtualAddress, map.VirtualAddress);
        trace("mapped into reservation at 0x%I64x (paging fence %I64u)\n",
              map.VirtualAddress, map.PagingFenceValue);
    }

    memset(&map, 0, sizeof(map));
    map.hPagingQueue = cpq.hPagingQueue;
    map.hAllocation = hAlloc;
    map.OffsetInPages = 0;
    map.SizeInPages = 1;
    map.Protection.Write = 1;
    Status = pMap(&map);
    ok_succeeded(Status, "Map at a kernel-chosen VA failed 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
    {
        FreshVa = map.VirtualAddress;
        ok(FreshVa != 0, "Fresh map returned a zero GPU VA\n");
        trace("mapped fresh at 0x%I64x\n", FreshVa);
    }

    if (FreshVa != 0)
    {
        memset(&fre, 0, sizeof(fre));
        fre.hAdapter = hAdapter;
        fre.BaseAddress = FreshVa;
        fre.Size = 0x1000;
        Status = pFree(&fre);
        ok_succeeded(Status, "Free of the fresh mapping failed 0x%08lX\n", (long)Status);
    }

cleanup_reservation:
    memset(&fre, 0, sizeof(fre));
    fre.hAdapter = hAdapter;
    fre.BaseAddress = rsv.VirtualAddress;
    fre.Size = 0x10000;
    Status = pFree(&fre);
    ok_succeeded(Status, "Free of the reservation failed 0x%08lX\n", (long)Status);

cleanup_alloc:
    memset(&da, 0, sizeof(da));
    da.hDevice = hDevice;
    da.phAllocationList = &hAlloc;
    da.AllocationCount = 1;
    Status = pDestroyAlloc(&da);
    ok_succeeded(Status, "DestroyAllocation failed 0x%08lX\n", (long)Status);
cleanup_queue:
    memset(&dpq, 0, sizeof(dpq));
    dpq.hPagingQueue = cpq.hPagingQueue;
    Status = pDestroyQueue(&dpq);
    ok_succeeded(Status, "DestroyPagingQueue failed 0x%08lX\n", (long)Status);
cleanup_device:
    DestroyTestDevice(hDevice);
    CloseAdapter(hAdapter);
}

START_TEST(gpuva)
{
    Test_ReserveGpuVa_NullArg();
    Test_MapGpuVa_NullArg();
    Test_FreeGpuVa_NullArg();
    Test_UpdateGpuVa_NullArg();
    Test_ReserveGpuVa_BadHandle();
    Test_GpuVa_MapCycle();
}

/* Automatic placement must never alias another live automatic mapping, even
 * when different threads concurrently publish their chosen addresses. NoAccess
 * mappings exercise allocation of VA ranges without vendor-private allocations. */
#define GPUVA_MAP_THREADS 8
#define GPUVA_MAP_ITERATIONS 64

typedef struct _GPUVA_MAP_THREAD
{
    PFND3DKMT_MAPGPUVIRTUALADDRESS Map;
    D3DKMT_HANDLE Queue;
    HANDLE Start;
    NTSTATUS Status[GPUVA_MAP_ITERATIONS];
    D3DGPU_VIRTUAL_ADDRESS Address[GPUVA_MAP_ITERATIONS];
} GPUVA_MAP_THREAD;

static DWORD WINAPI
MapGpuVaThread(void *Parameter)
{
    GPUVA_MAP_THREAD *Thread = Parameter;
    D3DDDI_MAPGPUVIRTUALADDRESS Map;
    UINT Index;

    WaitForSingleObject(Thread->Start, INFINITE);
    for (Index = 0; Index < GPUVA_MAP_ITERATIONS; ++Index)
    {
        memset(&Map, 0, sizeof(Map));
        Map.hPagingQueue = Thread->Queue;
        Map.SizeInPages = 1;
        Map.Protection.NoAccess = 1;
        Thread->Status[Index] = Thread->Map(&Map);
        Thread->Address[Index] = NT_SUCCESS(Thread->Status[Index]) ? Map.VirtualAddress : 0;
    }
    return 0;
}

START_TEST(gpuva_parallel)
{
    GPUVA_MAP_THREAD Data[GPUVA_MAP_THREADS] = {{0}};
    HANDLE Threads[GPUVA_MAP_THREADS], Start;
    D3DGPU_VIRTUAL_ADDRESS Addresses[GPUVA_MAP_THREADS * GPUVA_MAP_ITERATIONS];
    D3DKMT_HANDLE Adapter, Device;
    D3DKMT_CREATEPAGINGQUEUE Queue = {0};
    D3DDDI_DESTROYPAGINGQUEUE DestroyQueue;
    D3DDDI_MAPGPUVIRTUALADDRESS Probe = {0};
    D3DKMT_FREEGPUVIRTUALADDRESS Free = {0};
    UINT Created = 0, Count = 0, Thread, Index, Previous;
    BOOL Duplicate;
    NTSTATUS Status;

    LOADFN(PFND3DKMT_CREATEPAGINGQUEUE, CreateQueue, "D3DKMTCreatePagingQueue");
    LOADFN(PFND3DKMT_DESTROYPAGINGQUEUE, DeleteQueue, "D3DKMTDestroyPagingQueue");
    LOADFN(PFND3DKMT_MAPGPUVIRTUALADDRESS, Map, "D3DKMTMapGpuVirtualAddress");
    LOADFN(PFND3DKMT_FREEGPUVIRTUALADDRESS, FreeMap, "D3DKMTFreeGpuVirtualAddress");

    Adapter = OpenRenderAdapter();
    if (!Adapter) { skip("No render-capable adapter\n"); return; }
    Device = CreateTestDevice(Adapter);
    if (!Device) { skip("No test device\n"); CloseAdapter(Adapter); return; }
    Queue.hDevice = Device;
    Queue.Priority = D3DDDI_PAGINGQUEUE_PRIORITY_NORMAL;
    Status = CreateQueue(&Queue);
    if (!NT_SUCCESS(Status))
    {
        skip("Paging queue unavailable: %#lx\n", Status);
        goto CleanupDevice;
    }

    Probe.hPagingQueue = Queue.hPagingQueue;
    Probe.SizeInPages = 1;
    Probe.Protection.NoAccess = 1;
    Status = Map(&Probe);
    if (!NT_SUCCESS(Status))
    {
        skip("NoAccess automatic mappings unavailable: %#lx\n", Status);
        goto CleanupQueue;
    }
    Free.hAdapter = Adapter;
    Free.BaseAddress = Probe.VirtualAddress;
    Free.Size = 0x1000;
    Status = FreeMap(&Free);
    ok_succeeded(Status, "Free probe mapping failed: %#lx\n", Status);

    Start = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Start != NULL, "CreateEvent failed: %lu\n", GetLastError());
    if (!Start) goto CleanupQueue;
    for (Thread = 0; Thread < GPUVA_MAP_THREADS; ++Thread)
    {
        Data[Thread].Map = Map;
        Data[Thread].Queue = Queue.hPagingQueue;
        Data[Thread].Start = Start;
        Threads[Thread] = CreateThread(NULL, 0, MapGpuVaThread, &Data[Thread], 0, NULL);
        ok(Threads[Thread] != NULL, "CreateThread %u failed: %lu\n", Thread, GetLastError());
        if (!Threads[Thread]) break;
        ++Created;
    }
    SetEvent(Start);
    for (Thread = 0; Thread < Created; ++Thread)
    {
        WaitForSingleObject(Threads[Thread], INFINITE);
        CloseHandle(Threads[Thread]);
    }
    CloseHandle(Start);

    for (Thread = 0; Thread < Created; ++Thread)
    {
        for (Index = 0; Index < GPUVA_MAP_ITERATIONS; ++Index)
        {
            Status = Data[Thread].Status[Index];
            ok_succeeded(Status, "Thread %u map %u failed: %#lx\n", Thread, Index, Status);
            if (!NT_SUCCESS(Status)) continue;
            ok(Data[Thread].Address[Index] != 0, "Thread %u map %u returned zero\n", Thread, Index);
            if (!Data[Thread].Address[Index]) continue;
            Duplicate = FALSE;
            for (Previous = 0; Previous < Count; ++Previous)
                if (Addresses[Previous] == Data[Thread].Address[Index]) Duplicate = TRUE;
            ok(!Duplicate, "Thread %u map %u aliases live automatic mapping %#I64x\n",
               Thread, Index, Data[Thread].Address[Index]);
            if (!Duplicate) Addresses[Count++] = Data[Thread].Address[Index];
        }
    }
    trace("%u successful unique mappings from %u concurrent threads\n", Count, Created);
    for (Index = 0; Index < Count; ++Index)
    {
        Free.BaseAddress = Addresses[Index];
        Status = FreeMap(&Free);
        ok_succeeded(Status, "Free mapping %u failed: %#lx\n", Index, Status);
    }
CleanupQueue:
    DestroyQueue.hPagingQueue = Queue.hPagingQueue;
    Status = DeleteQueue(&DestroyQueue);
    ok_succeeded(Status, "DestroyPagingQueue failed: %#lx\n", Status);
CleanupDevice:
    DestroyTestDevice(Device);
    CloseAdapter(Adapter);
}

/* Every other thread reserves an address the system chooses while the rest map at addresses it chooses. */
#define GPUVA_RESERVE_SIZE 0x60000

typedef struct _GPUVA_RESERVE_THREAD
{
    PFND3DKMT_RESERVEGPUVIRTUALADDRESS Reserve;
    GPUVA_MAP_THREAD Common;
} GPUVA_RESERVE_THREAD;

static DWORD WINAPI
ReserveGpuVaThread(void *Parameter)
{
    GPUVA_RESERVE_THREAD *Thread = Parameter;
    D3DDDI_RESERVEGPUVIRTUALADDRESS Reserve;
    D3DDDI_MAPGPUVIRTUALADDRESS Map;
    D3DGPU_VIRTUAL_ADDRESS Address;
    NTSTATUS Status;
    UINT Index;

    WaitForSingleObject(Thread->Common.Start, INFINITE);
    for (Index = 0; Index < GPUVA_MAP_ITERATIONS; ++Index)
    {
        if (Thread->Reserve)
        {
            memset(&Reserve, 0, sizeof(Reserve));
            Reserve.hPagingQueue = Thread->Common.Queue;
            Reserve.Size = GPUVA_RESERVE_SIZE;
            Status = Thread->Reserve(&Reserve);
            Address = Reserve.VirtualAddress;
        }
        else
        {
            memset(&Map, 0, sizeof(Map));
            Map.hPagingQueue = Thread->Common.Queue;
            Map.SizeInPages = GPUVA_RESERVE_SIZE / 0x1000;
            Map.Protection.NoAccess = 1;
            Status = Thread->Common.Map(&Map);
            Address = Map.VirtualAddress;
        }
        Thread->Common.Status[Index] = Status;
        Thread->Common.Address[Index] = NT_SUCCESS(Status) ? Address : 0;
    }
    return 0;
}

START_TEST(gpuva_reserve_parallel)
{
    static GPUVA_RESERVE_THREAD Data[GPUVA_MAP_THREADS];
    static D3DGPU_VIRTUAL_ADDRESS Addresses[GPUVA_MAP_THREADS * GPUVA_MAP_ITERATIONS];
    HANDLE Threads[GPUVA_MAP_THREADS], Start;
    D3DKMT_HANDLE Adapter, Device;
    D3DKMT_CREATEPAGINGQUEUE Queue = {0};
    D3DDDI_DESTROYPAGINGQUEUE DestroyQueue;
    D3DDDI_RESERVEGPUVIRTUALADDRESS Probe = {0};
    D3DKMT_FREEGPUVIRTUALADDRESS Free = {0};
    D3DGPU_VIRTUAL_ADDRESS Address;
    UINT Created = 0, Count = 0, Thread, Index, Previous;
    BOOL Overlap;
    NTSTATUS Status;

    LOADFN(PFND3DKMT_CREATEPAGINGQUEUE, CreateQueue, "D3DKMTCreatePagingQueue");
    LOADFN(PFND3DKMT_DESTROYPAGINGQUEUE, DeleteQueue, "D3DKMTDestroyPagingQueue");
    LOADFN(PFND3DKMT_RESERVEGPUVIRTUALADDRESS, ReserveRange, "D3DKMTReserveGpuVirtualAddress");
    LOADFN(PFND3DKMT_MAPGPUVIRTUALADDRESS, Map, "D3DKMTMapGpuVirtualAddress");
    LOADFN(PFND3DKMT_FREEGPUVIRTUALADDRESS, FreeRange, "D3DKMTFreeGpuVirtualAddress");

    Adapter = OpenRenderAdapter();
    if (!Adapter) { skip("No render-capable adapter\n"); return; }
    Device = CreateTestDevice(Adapter);
    if (!Device) { skip("No test device\n"); CloseAdapter(Adapter); return; }
    Queue.hDevice = Device;
    Queue.Priority = D3DDDI_PAGINGQUEUE_PRIORITY_NORMAL;
    Status = CreateQueue(&Queue);
    if (!NT_SUCCESS(Status))
    {
        skip("Paging queue unavailable: %#lx\n", Status);
        goto CleanupDevice;
    }

    Probe.hPagingQueue = Queue.hPagingQueue;
    Probe.Size = GPUVA_RESERVE_SIZE;
    Status = ReserveRange(&Probe);
    if (!NT_SUCCESS(Status))
    {
        skip("Reservations unavailable: %#lx\n", Status);
        goto CleanupQueue;
    }
    Free.hAdapter = Adapter;
    Free.BaseAddress = Probe.VirtualAddress;
    Free.Size = GPUVA_RESERVE_SIZE;
    Status = FreeRange(&Free);
    ok_succeeded(Status, "Free probe reservation failed: %#lx\n", Status);

    Start = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Start != NULL, "CreateEvent failed: %lu\n", GetLastError());
    if (!Start) goto CleanupQueue;
    for (Thread = 0; Thread < GPUVA_MAP_THREADS; ++Thread)
    {
        Data[Thread].Reserve = (Thread & 1) ? NULL : ReserveRange;
        Data[Thread].Common.Map = Map;
        Data[Thread].Common.Queue = Queue.hPagingQueue;
        Data[Thread].Common.Start = Start;
        Threads[Thread] = CreateThread(NULL, 0, ReserveGpuVaThread, &Data[Thread], 0, NULL);
        ok(Threads[Thread] != NULL, "CreateThread %u failed: %lu\n", Thread, GetLastError());
        if (!Threads[Thread]) break;
        ++Created;
    }
    SetEvent(Start);
    for (Thread = 0; Thread < Created; ++Thread)
    {
        WaitForSingleObject(Threads[Thread], INFINITE);
        CloseHandle(Threads[Thread]);
    }
    CloseHandle(Start);

    for (Thread = 0; Thread < Created; ++Thread)
    {
        for (Index = 0; Index < GPUVA_MAP_ITERATIONS; ++Index)
        {
            Status = Data[Thread].Common.Status[Index];
            ok_succeeded(Status, "Thread %u %s %u failed: %#lx\n", Thread, Data[Thread].Reserve ? "reservation" : "map",
                         Index, Status);
            if (!NT_SUCCESS(Status)) continue;
            Address = Data[Thread].Common.Address[Index];
            ok(Address != 0, "Thread %u request %u returned zero\n", Thread, Index);
            if (!Address) continue;
            Overlap = FALSE;
            for (Previous = 0; Previous < Count; ++Previous)
                if (Address < Addresses[Previous] + GPUVA_RESERVE_SIZE && Addresses[Previous] < Address + GPUVA_RESERVE_SIZE)
                    Overlap = TRUE;
            ok(!Overlap, "Thread %u request %u overlaps a live range at %#I64x\n", Thread, Index, Address);
            if (!Overlap) Addresses[Count++] = Address;
        }
    }
    for (Index = 0; Index < Count; ++Index)
    {
        Free.BaseAddress = Addresses[Index];
        Status = FreeRange(&Free);
        ok_succeeded(Status, "Free range %u failed: %#lx\n", Index, Status);
    }
CleanupQueue:
    DestroyQueue.hPagingQueue = Queue.hPagingQueue;
    Status = DeleteQueue(&DestroyQueue);
    ok_succeeded(Status, "DestroyPagingQueue failed: %#lx\n", Status);
CleanupDevice:
    DestroyTestDevice(Device);
    CloseAdapter(Adapter);
}

/* A mapping that changes page tables is queued on the paging queue: the call hands out the fence value to wait for. */
START_TEST(gpuva_fence)
{
    static const struct { BOOL Reserved; D3DGPU_VIRTUAL_ADDRESS Minimum, Maximum; BOOL Zero; } Cases[] =
    {
        { TRUE, 0, 0, FALSE },
        { TRUE, 0, 0, TRUE },
        { FALSE, 0, 0, FALSE },
        { FALSE, 0, 0, TRUE },
        { FALSE, 0x1000000, 0x80000000, FALSE },
        { FALSE, 0x1000000, 0x80000000, TRUE },
    };
    D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU Wait = {0};
    D3DDDI_RESERVEGPUVIRTUALADDRESS Reserve = {0};
    D3DDDI_DESTROYPAGINGQUEUE DestroyQueue;
    D3DKMT_CREATEPAGINGQUEUE Queue = {0};
    D3DKMT_FREEGPUVIRTUALADDRESS Free = {0};
    D3DGPU_VIRTUAL_ADDRESS Addresses[ARRAYSIZE(Cases)] = {0};
    D3DKMT_HANDLE Adapter, Device;
    BOOL Software = FALSE;
    UINT64 Last = 0;
    NTSTATUS Status;
    UINT Index;

    LOADFN(PFND3DKMT_CREATEPAGINGQUEUE, CreateQueue, "D3DKMTCreatePagingQueue");
    LOADFN(PFND3DKMT_DESTROYPAGINGQUEUE, DeleteQueue, "D3DKMTDestroyPagingQueue");
    LOADFN(PFND3DKMT_RESERVEGPUVIRTUALADDRESS, ReserveRange, "D3DKMTReserveGpuVirtualAddress");
    LOADFN(PFND3DKMT_MAPGPUVIRTUALADDRESS, Map, "D3DKMTMapGpuVirtualAddress");
    LOADFN(PFND3DKMT_FREEGPUVIRTUALADDRESS, FreeMap, "D3DKMTFreeGpuVirtualAddress");
    LOADFN(PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU, WaitCpu, "D3DKMTWaitForSynchronizationObjectFromCpu");

    Adapter = OpenRenderAdapterEx(NULL, &Software);
    if (!Adapter || Software)
    {
        skip("No hardware adapter\n");
        if (Adapter) CloseAdapter(Adapter);
        return;
    }
    Device = CreateTestDevice(Adapter);
    if (!Device) { skip("No test device\n"); CloseAdapter(Adapter); return; }
    Queue.hDevice = Device;
    Queue.Priority = D3DDDI_PAGINGQUEUE_PRIORITY_NORMAL;
    Status = CreateQueue(&Queue);
    if (!NT_SUCCESS(Status))
    {
        skip("Paging queue unavailable: %#lx\n", Status);
        DestroyTestDevice(Device);
        CloseAdapter(Adapter);
        return;
    }
    ok(Queue.hSyncObject != 0 && Queue.FenceValueCPUVirtualAddress != NULL, "fence %#x at %p\n", Queue.hSyncObject, Queue.FenceValueCPUVirtualAddress);

    Reserve.hPagingQueue = Queue.hPagingQueue;
    Reserve.Size = 0x20000;
    Status = ReserveRange(&Reserve);
    ok(NT_SUCCESS(Status) && Reserve.VirtualAddress != 0, "reservation: %#lx at %#I64x, fence value %I64u\n", Status, Reserve.VirtualAddress, Reserve.PagingFenceValue);
    if (Reserve.PagingFenceValue > Last)
        Last = Reserve.PagingFenceValue;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        D3DDDI_MAPGPUVIRTUALADDRESS Request = {0};

        if (Cases[Index].Reserved && !Reserve.VirtualAddress)
            continue;
        Request.hPagingQueue = Queue.hPagingQueue;
        Request.SizeInPages = 16;
        if (Cases[Index].Reserved)
            Request.BaseAddress = Reserve.VirtualAddress + Index * 0x10000;
        Request.MinimumAddress = Cases[Index].Minimum;
        Request.MaximumAddress = Cases[Index].Maximum;
        if (Cases[Index].Zero)
            Request.Protection.Zero = 1;
        else
            Request.Protection.NoAccess = 1;
        Status = Map(&Request);
        /* Without access there may be nothing to change. */
        if (Cases[Index].Zero || Status != STATUS_SUCCESS)
            ok(Status == STATUS_PENDING, "map %u: %#lx\n", Index, Status);
        if (!NT_SUCCESS(Status))
            continue;
        ok(Request.VirtualAddress != 0 && (!Request.BaseAddress || Request.VirtualAddress == Request.BaseAddress), "map %u: at %#I64x, asked for %#I64x\n", Index,
           Request.VirtualAddress, Request.BaseAddress);
        if (Status == STATUS_PENDING)
            ok(Request.PagingFenceValue > Last, "map %u: fence value %I64u after %I64u\n", Index, Request.PagingFenceValue, Last);
        else
            ok(Request.PagingFenceValue == 0, "map %u: fence value %I64u without a wait\n", Index, Request.PagingFenceValue);
        if (!Cases[Index].Reserved)
            Addresses[Index] = Request.VirtualAddress;
        if (Request.PagingFenceValue > Last)
            Last = Request.PagingFenceValue;
    }
    if (Last)
    {
        Wait.hDevice = Device;
        Wait.ObjectCount = 1;
        Wait.ObjectHandleArray = &Queue.hSyncObject;
        Wait.FenceValueArray = &Last;
        Status = WaitCpu(&Wait);
        ok(Status == STATUS_SUCCESS, "waiting for %I64u: %#lx\n", Last, Status);
        ok(*(volatile UINT64 *)Queue.FenceValueCPUVirtualAddress >= Last, "fence at %I64u, expected %I64u\n",
           *(volatile UINT64 *)Queue.FenceValueCPUVirtualAddress, Last);
    }

    Free.hAdapter = Adapter;
    Free.Size = 0x10000;
    for (Index = 0; Index < ARRAYSIZE(Addresses); ++Index)
    {
        if (!Addresses[Index])
            continue;
        Free.BaseAddress = Addresses[Index];
        Status = FreeMap(&Free);
        ok(Status == STATUS_SUCCESS, "free %u: %#lx\n", Index, Status);
    }
    if (Reserve.VirtualAddress)
    {
        Free.BaseAddress = Reserve.VirtualAddress;
        Free.Size = Reserve.Size;
        Status = FreeMap(&Free);
        ok(Status == STATUS_SUCCESS, "free of the reservation: %#lx\n", Status);
    }
    memset(&DestroyQueue, 0, sizeof(DestroyQueue));
    DestroyQueue.hPagingQueue = Queue.hPagingQueue;
    Status = DeleteQueue(&DestroyQueue);
    ok(NT_SUCCESS(Status), "destroying the queue: %#lx\n", Status);
    DestroyTestDevice(Device);
    CloseAdapter(Adapter);
}

/* Drivers reserve GPU ranges at addresses of their own choice, so nothing the kernel places by itself may lie in their way. */
START_TEST(gpuva_fence_place)
{
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Fences[4];
    D3DKMT_DESTROYSYNCHRONIZATIONOBJECT DestroyFence = {0};
    D3DDDI_RESERVEGPUVIRTUALADDRESS Block = {0}, Behind = {0};
    D3DDDI_DESTROYPAGINGQUEUE DestroyQueue = {0};
    D3DKMT_CREATEPAGINGQUEUE Queue = {0};
    D3DKMT_FREEGPUVIRTUALADDRESS Free = {0};
    D3DKMT_HANDLE Adapter, Device;
    NTSTATUS Status;
    UINT Index;

    LOADFN(PFND3DKMT_CREATEPAGINGQUEUE, CreateQueue, "D3DKMTCreatePagingQueue");
    LOADFN(PFND3DKMT_DESTROYPAGINGQUEUE, DeleteQueue, "D3DKMTDestroyPagingQueue");
    LOADFN(PFND3DKMT_RESERVEGPUVIRTUALADDRESS, ReserveRange, "D3DKMTReserveGpuVirtualAddress");
    LOADFN(PFND3DKMT_FREEGPUVIRTUALADDRESS, FreeMap, "D3DKMTFreeGpuVirtualAddress");
    LOADFN(PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2, CreateFence, "D3DKMTCreateSynchronizationObject2");
    LOADFN(PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT, DeleteFence, "D3DKMTDestroySynchronizationObject");

    memset(Fences, 0, sizeof(Fences));
    Adapter = OpenRenderAdapter();
    if (!Adapter) { skip("No render-capable adapter\n"); return; }
    Device = CreateTestDevice(Adapter);
    if (!Device) { skip("No test device\n"); CloseAdapter(Adapter); return; }
    Queue.hDevice = Device;
    Queue.Priority = D3DDDI_PAGINGQUEUE_PRIORITY_NORMAL;
    Status = CreateQueue(&Queue);
    Block.hPagingQueue = Queue.hPagingQueue;
    Block.MinimumAddress = 0x10000;
    Block.MaximumAddress = 0xffffffff;
    Block.Size = 0x4000000;
    if (NT_SUCCESS(Status))
        Status = ReserveRange(&Block);
    if (!NT_SUCCESS(Status))
    {
        skip("No GPU address reservations: %#lx\n", Status);
    }
    else
    {
        for (Index = 0; Index < ARRAYSIZE(Fences); ++Index)
        {
            Fences[Index].hDevice = Device;
            Fences[Index].Info.Type = D3DDDI_MONITORED_FENCE;
            Status = CreateFence(&Fences[Index]);
            ok(Status == STATUS_SUCCESS, "fence %u: %#lx\n", Index, Status);
            ok(Fences[Index].Info.MonitoredFence.FenceValueGPUVirtualAddress != 0, "fence %u has no GPU address\n", Index);
            trace("block at %#I64x, fence %u at %#I64x\n", Block.VirtualAddress, Index, Fences[Index].Info.MonitoredFence.FenceValueGPUVirtualAddress);
        }
        Behind.hPagingQueue = Queue.hPagingQueue;
        Behind.BaseAddress = Block.VirtualAddress + Block.Size;
        Behind.Size = 0x2000000;
        Status = ReserveRange(&Behind);
        ok(NT_SUCCESS(Status) && Behind.VirtualAddress == Behind.BaseAddress, "range at %#I64x: %#lx, %#I64x\n", Behind.BaseAddress, Status, Behind.VirtualAddress);

        Free.hAdapter = Adapter;
        if (NT_SUCCESS(Status))
        {
            Free.BaseAddress = Behind.VirtualAddress;
            Free.Size = Behind.Size;
            ok_succeeded(FreeMap(&Free), "free behind the block\n");
        }
        Free.BaseAddress = Block.VirtualAddress;
        Free.Size = Block.Size;
        ok_succeeded(FreeMap(&Free), "free of the block\n");
    }
    for (Index = 0; Index < ARRAYSIZE(Fences); ++Index)
    {
        DestroyFence.hSyncObject = Fences[Index].hSyncObject;
        if (DestroyFence.hSyncObject)
            ok_succeeded(DeleteFence(&DestroyFence), "destroying fence %u\n", Index);
    }
    DestroyQueue.hPagingQueue = Queue.hPagingQueue;
    if (DestroyQueue.hPagingQueue)
        DeleteQueue(&DestroyQueue);
    DestroyTestDevice(Device);
    CloseAdapter(Adapter);
}

#define SPREAD_MAPPINGS 8192
#define SPREAD_STRIDE   0x200000ULL

/* Every mapping needs a page table of its own. */
START_TEST(gpuva_spread)
{
    PFND3DKMT_CREATEPAGINGQUEUE pfnCreateQueue = (PFND3DKMT_CREATEPAGINGQUEUE)LoadD3DKMTProc("D3DKMTCreatePagingQueue");
    PFND3DKMT_DESTROYPAGINGQUEUE pfnDestroyQueue = (PFND3DKMT_DESTROYPAGINGQUEUE)LoadD3DKMTProc("D3DKMTDestroyPagingQueue");
    PFND3DKMT_RESERVEGPUVIRTUALADDRESS pfnReserve = (PFND3DKMT_RESERVEGPUVIRTUALADDRESS)LoadD3DKMTProc("D3DKMTReserveGpuVirtualAddress");
    PFND3DKMT_MAPGPUVIRTUALADDRESS pfnMap = (PFND3DKMT_MAPGPUVIRTUALADDRESS)LoadD3DKMTProc("D3DKMTMapGpuVirtualAddress");
    PFND3DKMT_FREEGPUVIRTUALADDRESS pfnFree = (PFND3DKMT_FREEGPUVIRTUALADDRESS)LoadD3DKMTProc("D3DKMTFreeGpuVirtualAddress");
    D3DKMT_HANDLE Adapter, Device;
    D3DKMT_CREATEPAGINGQUEUE Queue;
    D3DDDI_DESTROYPAGINGQUEUE DestroyQueue;
    D3DDDI_RESERVEGPUVIRTUALADDRESS Reserve;
    D3DKMT_FREEGPUVIRTUALADDRESS Free;
    NTSTATUS Status;
    UINT Index;

    if (!pfnCreateQueue || !pfnDestroyQueue || !pfnReserve || !pfnMap || !pfnFree)
    {
        skip("GPU virtual addresses are not available\n");
        return;
    }
    Adapter = OpenRenderAdapter();
    if (!Adapter)
    {
        skip("No render-capable adapter\n");
        return;
    }
    Device = CreateTestDevice(Adapter);
    if (!Device)
    {
        skip("CreateDevice failed\n");
        CloseAdapter(Adapter);
        return;
    }
    memset(&Queue, 0, sizeof(Queue));
    Queue.hDevice = Device;
    Status = pfnCreateQueue(&Queue);
    if (!NT_SUCCESS(Status))
    {
        skip("No paging queue: 0x%08lx\n", Status);
        goto Done;
    }
    memset(&Reserve, 0, sizeof(Reserve));
    Reserve.hPagingQueue = Queue.hPagingQueue;
    Reserve.Size = SPREAD_STRIDE;
    Status = pfnReserve(&Reserve);
    if (!NT_SUCCESS(Status))
    {
        skip("No GPU address reservations: 0x%08lx\n", Status);
        goto DestroyPagingQueue;
    }
    Reserve.VirtualAddress = 0;
    Reserve.Size = SPREAD_MAPPINGS * SPREAD_STRIDE;
    Status = pfnReserve(&Reserve);
    ok(NT_SUCCESS(Status) && Reserve.VirtualAddress != 0, "Reservation: 0x%08lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        for (Index = 0; Index < SPREAD_MAPPINGS; Index++)
        {
            D3DDDI_MAPGPUVIRTUALADDRESS Map;

            memset(&Map, 0, sizeof(Map));
            Map.hPagingQueue = Queue.hPagingQueue;
            Map.BaseAddress = Reserve.VirtualAddress + Index * SPREAD_STRIDE;
            Map.SizeInPages = 1;
            Map.Protection.Zero = 1;
            Status = pfnMap(&Map);
            if (!NT_SUCCESS(Status) || Map.VirtualAddress != Map.BaseAddress)
                break;
        }
        ok(Index == SPREAD_MAPPINGS, "Mapping %u of %u returned 0x%08lx\n", Index, SPREAD_MAPPINGS, Status);
        memset(&Free, 0, sizeof(Free));
        Free.hAdapter = Adapter;
        Free.BaseAddress = Reserve.VirtualAddress;
        Free.Size = Reserve.Size;
        Status = pfnFree(&Free);
        ok(Status == STATUS_SUCCESS, "Free: 0x%08lx\n", Status);
    }
DestroyPagingQueue:
    memset(&DestroyQueue, 0, sizeof(DestroyQueue));
    DestroyQueue.hPagingQueue = Queue.hPagingQueue;
    Status = pfnDestroyQueue(&DestroyQueue);
    ok(Status == STATUS_SUCCESS, "Destroying the paging queue: 0x%08lx\n", Status);
Done:
    DestroyTestDevice(Device);
    CloseAdapter(Adapter);
}

/* Fences share pages at the bottom of the GPU address space, so the space above 4 GB stays for drivers that reserve it at fixed addresses. */
START_TEST(gpuva_fence_low)
{
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Fences[2];
    D3DKMT_DESTROYSYNCHRONIZATIONOBJECT DestroyFence = {0};
    D3DDDI_RESERVEGPUVIRTUALADDRESS Anywhere = {0};
    D3DDDI_DESTROYPAGINGQUEUE DestroyQueue = {0};
    D3DKMT_CREATEPAGINGQUEUE Queue = {0};
    D3DKMT_FREEGPUVIRTUALADDRESS Free = {0};
    D3DKMT_HANDLE Adapter, Device;
    NTSTATUS Status;
    UINT Index;

    LOADFN(PFND3DKMT_CREATEPAGINGQUEUE, CreateQueue, "D3DKMTCreatePagingQueue");
    LOADFN(PFND3DKMT_DESTROYPAGINGQUEUE, DeleteQueue, "D3DKMTDestroyPagingQueue");
    LOADFN(PFND3DKMT_RESERVEGPUVIRTUALADDRESS, ReserveRange, "D3DKMTReserveGpuVirtualAddress");
    LOADFN(PFND3DKMT_FREEGPUVIRTUALADDRESS, FreeMap, "D3DKMTFreeGpuVirtualAddress");
    LOADFN(PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2, CreateFence, "D3DKMTCreateSynchronizationObject2");
    LOADFN(PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT, DeleteFence, "D3DKMTDestroySynchronizationObject");

    memset(Fences, 0, sizeof(Fences));
    Adapter = OpenRenderAdapter();
    if (!Adapter) { skip("No render-capable adapter\n"); return; }
    Device = CreateTestDevice(Adapter);
    if (!Device) { skip("No test device\n"); CloseAdapter(Adapter); return; }
    Queue.hDevice = Device;
    Queue.Priority = D3DDDI_PAGINGQUEUE_PRIORITY_NORMAL;
    Status = CreateQueue(&Queue);
    if (!NT_SUCCESS(Status))
    {
        skip("No paging queue: %#lx\n", Status);
        DestroyTestDevice(Device);
        CloseAdapter(Adapter);
        return;
    }
    trace("paging queue fence at cpu %p\n", Queue.FenceValueCPUVirtualAddress);
    for (Index = 0; Index < ARRAYSIZE(Fences); ++Index)
    {
        Fences[Index].hDevice = Device;
        Fences[Index].Info.Type = D3DDDI_MONITORED_FENCE;
        Status = CreateFence(&Fences[Index]);
        ok(Status == STATUS_SUCCESS, "fence %u: %#lx\n", Index, Status);
        trace("fence %u at %#I64x, cpu %p\n", Index, Fences[Index].Info.MonitoredFence.FenceValueGPUVirtualAddress,
              Fences[Index].Info.MonitoredFence.FenceValueCPUVirtualAddress);
        ok(Fences[Index].Info.MonitoredFence.FenceValueGPUVirtualAddress != 0, "fence %u has no GPU address\n", Index);
        ok(Fences[Index].Info.MonitoredFence.FenceValueGPUVirtualAddress < 0x100000000ULL, "fence %u at %#I64x\n",
           Index, Fences[Index].Info.MonitoredFence.FenceValueGPUVirtualAddress);
    }
    ok(Fences[1].Info.MonitoredFence.FenceValueGPUVirtualAddress == Fences[0].Info.MonitoredFence.FenceValueGPUVirtualAddress + 0x40,
       "fences at %#I64x and %#I64x\n", Fences[0].Info.MonitoredFence.FenceValueGPUVirtualAddress,
       Fences[1].Info.MonitoredFence.FenceValueGPUVirtualAddress);

    Anywhere.hPagingQueue = Queue.hPagingQueue;
    Anywhere.Size = 0x10000;
    Status = ReserveRange(&Anywhere);
    ok(Status == STATUS_SUCCESS, "range without an address: %#lx\n", Status);
    trace("range without an address at %#I64x\n", Anywhere.VirtualAddress);
    if (Anywhere.VirtualAddress)
    {
        Free.hAdapter = Adapter;
        Free.BaseAddress = Anywhere.VirtualAddress;
        Free.Size = Anywhere.Size;
        ok_succeeded(FreeMap(&Free), "free of the range without an address\n");
    }
    for (Index = 0; Index < ARRAYSIZE(Fences); ++Index)
    {
        DestroyFence.hSyncObject = Fences[Index].hSyncObject;
        if (DestroyFence.hSyncObject)
            ok_succeeded(DeleteFence(&DestroyFence), "destroying fence %u\n", Index);
    }
    DestroyQueue.hPagingQueue = Queue.hPagingQueue;
    DeleteQueue(&DestroyQueue);
    DestroyTestDevice(Device);
    CloseAdapter(Adapter);
}
