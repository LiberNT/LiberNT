/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Software GPU timeout detection and recovery on the render path
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#include "precomp.h"
#include <drivers/directx/softgpu_2d_shared.h>

#define TDR_WAIT_MS 15000

static PFND3DKMT_QUERYADAPTERINFO QueryAdapter;
static PFND3DKMT_CREATEDEVICE CreateDevice;
static PFND3DKMT_CREATECONTEXT CreateContext;
static PFND3DKMT_DESTROYCONTEXT DestroyContext;
static PFND3DKMT_RENDER Render;
static PFND3DKMT_CREATEALLOCATION CreateAlloc;
static PFND3DKMT_DESTROYALLOCATION DestroyAlloc;
static PFND3DKMT_LOCK2 Lock;
static PFND3DKMT_UNLOCK2 Unlock;
static PFND3DKMT_LOCK WaitLock;
static PFND3DKMT_UNLOCK WaitUnlock;
static PFND3DKMT_GETDEVICESTATE GetState;

typedef struct _TDR_CONTEXT
{
    D3DKMT_HANDLE hDevice;
    D3DKMT_HANDLE hContext;
    D3DKMT_HANDLE hAlloc;
    VOID *pCommandBuffer;
    UINT CommandBufferSize;
    D3DDDI_ALLOCATIONLIST *pAllocationList;
    D3DDDI_PATCHLOCATIONLIST *pPatchLocationList;
} TDR_CONTEXT;

static BOOL IsSoftGpu(D3DKMT_HANDLE hAdapter)
{
    D3DKMT_UMDFILENAMEINFO info = {0};
    D3DKMT_QUERYADAPTERINFO query = {0};
    const WCHAR *base, *cursor;

    info.Version = KMTUMDVERSION_DX11;
    query.hAdapter = hAdapter;
    query.Type = KMTQAITYPE_UMDRIVERNAME;
    query.pPrivateDriverData = &info;
    query.PrivateDriverDataSize = sizeof(info);
    if (!NT_SUCCESS(QueryAdapter(&query)))
        return FALSE;
    info.UmdFileName[ARRAY_SIZE(info.UmdFileName) - 1] = 0;
    base = info.UmdFileName;
    for (cursor = base; *cursor; ++cursor)
        if (*cursor == L'\\' || *cursor == L'/')
            base = cursor + 1;
    return lstrcmpiW(base, L"softgpud3d.dll") == 0;
}

static void TdrTeardown(TDR_CONTEXT *Ctx)
{
    if (Ctx->hAlloc)
    {
        D3DKMT_DESTROYALLOCATION da = {0};

        da.hDevice = Ctx->hDevice;
        da.AllocationCount = 1;
        da.phAllocationList = &Ctx->hAlloc;
        DestroyAlloc(&da);
    }
    if (Ctx->hContext)
    {
        D3DKMT_DESTROYCONTEXT dc = {0};

        dc.hContext = Ctx->hContext;
        DestroyContext(&dc);
    }
    DestroyTestDevice(Ctx->hDevice);
    memset(Ctx, 0, sizeof(*Ctx));
}

static BOOL TdrSetup(D3DKMT_HANDLE hAdapter, TDR_CONTEXT *Ctx)
{
    D3DKMT_CREATEDEVICE cd = {0};
    D3DKMT_CREATECONTEXT cc = {0};
    D3DKMT_CREATEALLOCATION ca = {0};
    D3DDDI_ALLOCATIONINFO ai = {0};
    D3DKMT_LOCK2 lock = {0};
    D3DKMT_UNLOCK2 unlock = {0};
    NTSTATUS status;

    memset(Ctx, 0, sizeof(*Ctx));
    cd.hAdapter = hAdapter;
    status = CreateDevice(&cd);
    ok_succeeded(status, "CreateDevice: 0x%08lx\n", status);
    if (!NT_SUCCESS(status))
        return FALSE;
    Ctx->hDevice = cd.hDevice;

    cc.hDevice = Ctx->hDevice;
    status = CreateContext(&cc);
    ok_succeeded(status, "CreateContext: 0x%08lx\n", status);
    if (!NT_SUCCESS(status))
        goto fail;
    Ctx->hContext = cc.hContext;
    Ctx->pCommandBuffer = cc.pCommandBuffer;
    Ctx->CommandBufferSize = cc.CommandBufferSize;
    Ctx->pAllocationList = cc.pAllocationList;
    Ctx->pPatchLocationList = cc.pPatchLocationList;
    ok(Ctx->pCommandBuffer != NULL && Ctx->CommandBufferSize >= 2 * sizeof(SOFTGPU_CMD) &&
       Ctx->pAllocationList != NULL && Ctx->pPatchLocationList != NULL,
       "context has no usable command, allocation or patch list\n");
    if (Ctx->pCommandBuffer == NULL || Ctx->CommandBufferSize < 2 * sizeof(SOFTGPU_CMD) ||
        Ctx->pAllocationList == NULL || Ctx->pPatchLocationList == NULL)
        goto fail;

    ca.hDevice = Ctx->hDevice;
    ca.NumAllocations = 1;
    ca.pAllocationInfo = &ai;
    status = CreateAlloc(&ca);
    ok_succeeded(status, "CreateAllocation: 0x%08lx\n", status);
    if (!NT_SUCCESS(status))
        goto fail;
    Ctx->hAlloc = ai.hAllocation;

    lock.hDevice = Ctx->hDevice;
    lock.hAllocation = Ctx->hAlloc;
    status = Lock(&lock);
    ok_succeeded(status, "Lock: 0x%08lx\n", status);
    if (!NT_SUCCESS(status))
        goto fail;
    *(volatile UINT64 *)lock.pData = 0;
    unlock.hDevice = Ctx->hDevice;
    unlock.hAllocation = Ctx->hAlloc;
    Unlock(&unlock);
    return TRUE;

fail:
    TdrTeardown(Ctx);
    return FALSE;
}

static NTSTATUS TdrRenderFences(TDR_CONTEXT *Ctx, const ULONG *Ops, const UINT64 *Values, UINT Count)
{
    D3DKMT_RENDER render = {0};
    SOFTGPU_CMD *Cmd = Ctx->pCommandBuffer;
    NTSTATUS status;
    UINT i;

    memset(Cmd, 0, Count * sizeof(*Cmd));
    memset(&Ctx->pAllocationList[0], 0, sizeof(Ctx->pAllocationList[0]));
    Ctx->pAllocationList[0].hAllocation = Ctx->hAlloc;
    Ctx->pAllocationList[0].WriteOperation = 1;
    for (i = 0; i < Count; i++)
    {
        Cmd[i].Magic = SOFTGPU_CMD_MAGIC;
        Cmd[i].Size = sizeof(Cmd[i]);
        Cmd[i].Op = Ops[i];
        Cmd[i].FenceValue = Values[i];
        memset(&Ctx->pPatchLocationList[i], 0, sizeof(Ctx->pPatchLocationList[i]));
        Ctx->pPatchLocationList[i].AllocationIndex = 0;
        Ctx->pPatchLocationList[i].PatchOffset =
            i * sizeof(SOFTGPU_CMD) + FIELD_OFFSET(SOFTGPU_CMD, DstAddress);
    }

    render.hContext = Ctx->hContext;
    render.CommandLength = Count * sizeof(SOFTGPU_CMD);
    render.AllocationCount = 1;
    render.PatchLocationCount = Count;
    status = Render(&render);
    if (NT_SUCCESS(status))
    {
        Ctx->pCommandBuffer = render.pNewCommandBuffer;
        Ctx->CommandBufferSize = render.NewCommandBufferSize;
        Ctx->pAllocationList = render.pNewAllocationList;
        Ctx->pPatchLocationList = render.pNewPatchLocationList;
    }
    return status;
}

static UINT64 TdrReadFence(TDR_CONTEXT *Ctx)
{
    D3DKMT_LOCK lock = {0};
    D3DKMT_UNLOCK unlock = {0};
    UINT64 value;

    lock.hDevice = Ctx->hDevice;
    lock.hAllocation = Ctx->hAlloc;
    if (!NT_SUCCESS(WaitLock(&lock)))
        return ~(UINT64)0;
    value = *(volatile UINT64 *)lock.pData;
    unlock.hDevice = Ctx->hDevice;
    unlock.NumAllocations = 1;
    unlock.phAllocations = &Ctx->hAlloc;
    WaitUnlock(&unlock);
    return value;
}

static BOOL TdrSignalAndWait(TDR_CONTEXT *Ctx, UINT64 Value)
{
    static const ULONG Ops[2] = { SOFTGPU_CMD_OP_SIGNAL_FENCE, SOFTGPU_CMD_OP_WAIT_FENCE };
    UINT64 Values[2];
    NTSTATUS status;
    UINT64 seen;

    Values[0] = Values[1] = Value;
    status = TdrRenderFences(Ctx, Ops, Values, 2);
    ok_succeeded(status, "Render signal+wait %I64u: 0x%08lx\n", Value, status);
    if (!NT_SUCCESS(status))
        return FALSE;
    seen = TdrReadFence(Ctx);
    ok(seen == Value, "fence word %I64u, expected %I64u\n", seen, Value);
    return seen == Value;
}

static D3DKMT_DEVICEEXECUTION_STATE TdrExecutionState(D3DKMT_HANDLE hDevice)
{
    D3DKMT_GETDEVICESTATE state = {0};

    state.hDevice = hDevice;
    state.StateType = D3DKMT_DEVICESTATE_EXECUTION;
    if (!NT_SUCCESS(GetState(&state)))
        return D3DKMT_DEVICEEXECUTION_ERROR_DMAFAULT;
    return state.ExecutionState;
}

START_TEST(softgpu_tdr)
{
    static const ULONG HangOp = SOFTGPU_CMD_OP_WAIT_FENCE;
    static const UINT64 HangValue = 2;
    D3DKMT_HANDLE hAdapter;
    TDR_CONTEXT Hung = {0}, Fresh = {0};
    D3DKMT_DEVICEEXECUTION_STATE state = D3DKMT_DEVICEEXECUTION_ACTIVE;
    DWORD start, elapsed;
    NTSTATUS status;

    QueryAdapter = (PFND3DKMT_QUERYADAPTERINFO)LoadD3DKMTProc("D3DKMTQueryAdapterInfo");
    CreateDevice = (PFND3DKMT_CREATEDEVICE)LoadD3DKMTProc("D3DKMTCreateDevice");
    CreateContext = (PFND3DKMT_CREATECONTEXT)LoadD3DKMTProc("D3DKMTCreateContext");
    DestroyContext = (PFND3DKMT_DESTROYCONTEXT)LoadD3DKMTProc("D3DKMTDestroyContext");
    Render = (PFND3DKMT_RENDER)LoadD3DKMTProc("D3DKMTRender");
    CreateAlloc = (PFND3DKMT_CREATEALLOCATION)LoadD3DKMTProc("D3DKMTCreateAllocation");
    DestroyAlloc = (PFND3DKMT_DESTROYALLOCATION)LoadD3DKMTProc("D3DKMTDestroyAllocation");
    Lock = (PFND3DKMT_LOCK2)LoadD3DKMTProc("D3DKMTLock2");
    Unlock = (PFND3DKMT_UNLOCK2)LoadD3DKMTProc("D3DKMTUnlock2");
    WaitLock = (PFND3DKMT_LOCK)LoadD3DKMTProc("D3DKMTLock");
    WaitUnlock = (PFND3DKMT_UNLOCK)LoadD3DKMTProc("D3DKMTUnlock");
    GetState = (PFND3DKMT_GETDEVICESTATE)LoadD3DKMTProc("D3DKMTGetDeviceState");
    if (!QueryAdapter || !CreateDevice || !CreateContext || !DestroyContext || !Render || !CreateAlloc ||
        !DestroyAlloc || !Lock || !Unlock || !WaitLock || !WaitUnlock || !GetState)
    {
        skip("render-path entry points not exported\n");
        return;
    }

    hAdapter = OpenAdapterFromDisplay1();
    if (!hAdapter)
    {
        skip("No adapter on \\\\.\\DISPLAY1\n");
        return;
    }
    if (!IsSoftGpu(hAdapter))
    {
        skip("This test requires the LiberNT software GPU\n");
        goto cleanup;
    }

    if (!TdrSetup(hAdapter, &Hung))
        goto cleanup;
    if (!TdrSignalAndWait(&Hung, 1))
        goto cleanup;

    status = TdrRenderFences(&Hung, &HangOp, &HangValue, 1);
    ok_succeeded(status, "Render of the unsatisfiable wait: 0x%08lx\n", status);
    if (!NT_SUCCESS(status))
        goto cleanup;

    start = GetTickCount();
    do
    {
        Sleep(100);
        state = TdrExecutionState(Hung.hDevice);
        elapsed = GetTickCount() - start;
    } while ((state == D3DKMT_DEVICEEXECUTION_ACTIVE || state == D3DKMT_DEVICEEXECUTION_RESET) &&
             elapsed < TDR_WAIT_MS);
    trace("execution state %d after %lu ms\n", state, elapsed);
    ok(state == D3DKMT_DEVICEEXECUTION_HUNG,
       "device with a never-completing packet is in state %d after %lu ms\n", state, elapsed);
    if (state != D3DKMT_DEVICEEXECUTION_HUNG)
        goto cleanup;

    if (!TdrSetup(hAdapter, &Fresh))
        goto cleanup;
    ok(TdrExecutionState(Fresh.hDevice) == D3DKMT_DEVICEEXECUTION_ACTIVE,
       "a device created after recovery is not active\n");
    TdrSignalAndWait(&Fresh, 3);
    TdrSignalAndWait(&Fresh, 4);

cleanup:
    TdrTeardown(&Fresh);
    TdrTeardown(&Hung);
    CloseAdapter(hAdapter);
}

static BOOL TdrWriteHeld(volatile UINT64 *Data, UINT64 Value)
{
    BOOL Written = FALSE;

    _SEH2_TRY
    {
        *Data = Value;
        Written = (*Data == Value);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Written = FALSE;
    }
    _SEH2_END;
    return Written;
}

START_TEST(softgpu_tdr_held_lock)
{
    static const ULONG HangOp = SOFTGPU_CMD_OP_WAIT_FENCE;
    static const UINT64 HangValue = 2;
    D3DKMT_HANDLE hAdapter;
    TDR_CONTEXT Hung = {0};
    D3DKMT_CREATEALLOCATION ca = {0};
    D3DDDI_ALLOCATIONINFO ai = {0};
    D3DKMT_LOCK2 lock = {0};
    D3DKMT_UNLOCK2 unlock = {0};
    D3DKMT_DESTROYALLOCATION da = {0};
    D3DKMT_HANDLE hHeld = 0;
    D3DKMT_DEVICEEXECUTION_STATE state = D3DKMT_DEVICEEXECUTION_ACTIVE;
    DWORD start, elapsed;
    NTSTATUS status;

    QueryAdapter = (PFND3DKMT_QUERYADAPTERINFO)LoadD3DKMTProc("D3DKMTQueryAdapterInfo");
    CreateDevice = (PFND3DKMT_CREATEDEVICE)LoadD3DKMTProc("D3DKMTCreateDevice");
    CreateContext = (PFND3DKMT_CREATECONTEXT)LoadD3DKMTProc("D3DKMTCreateContext");
    DestroyContext = (PFND3DKMT_DESTROYCONTEXT)LoadD3DKMTProc("D3DKMTDestroyContext");
    Render = (PFND3DKMT_RENDER)LoadD3DKMTProc("D3DKMTRender");
    CreateAlloc = (PFND3DKMT_CREATEALLOCATION)LoadD3DKMTProc("D3DKMTCreateAllocation");
    DestroyAlloc = (PFND3DKMT_DESTROYALLOCATION)LoadD3DKMTProc("D3DKMTDestroyAllocation");
    Lock = (PFND3DKMT_LOCK2)LoadD3DKMTProc("D3DKMTLock2");
    Unlock = (PFND3DKMT_UNLOCK2)LoadD3DKMTProc("D3DKMTUnlock2");
    WaitLock = (PFND3DKMT_LOCK)LoadD3DKMTProc("D3DKMTLock");
    WaitUnlock = (PFND3DKMT_UNLOCK)LoadD3DKMTProc("D3DKMTUnlock");
    GetState = (PFND3DKMT_GETDEVICESTATE)LoadD3DKMTProc("D3DKMTGetDeviceState");
    if (!QueryAdapter || !CreateDevice || !CreateContext || !DestroyContext || !Render || !CreateAlloc ||
        !DestroyAlloc || !Lock || !Unlock || !WaitLock || !WaitUnlock || !GetState)
    {
        skip("render-path entry points not exported\n");
        return;
    }

    hAdapter = OpenAdapterFromDisplay1();
    if (!hAdapter)
    {
        skip("No adapter on \\\\.\\DISPLAY1\n");
        return;
    }
    if (!IsSoftGpu(hAdapter))
    {
        skip("This test requires the LiberNT software GPU\n");
        goto cleanup;
    }

    if (!TdrSetup(hAdapter, &Hung))
        goto cleanup;
    if (!TdrSignalAndWait(&Hung, 1))
        goto cleanup;

    ca.hDevice = Hung.hDevice;
    ca.NumAllocations = 1;
    ca.pAllocationInfo = &ai;
    status = CreateAlloc(&ca);
    ok_succeeded(status, "CreateAllocation of the held allocation: 0x%08lx\n", status);
    if (!NT_SUCCESS(status))
        goto cleanup;
    hHeld = ai.hAllocation;

    lock.hDevice = Hung.hDevice;
    lock.hAllocation = hHeld;
    status = Lock(&lock);
    ok_succeeded(status, "Lock of the held allocation: 0x%08lx\n", status);
    if (!NT_SUCCESS(status))
        goto cleanup;
    ok(TdrWriteHeld(lock.pData, 0x1111), "the held lock is not writable before the timeout\n");

    status = TdrRenderFences(&Hung, &HangOp, &HangValue, 1);
    ok_succeeded(status, "Render of the unsatisfiable wait: 0x%08lx\n", status);
    if (!NT_SUCCESS(status))
        goto unlock;

    start = GetTickCount();
    do
    {
        Sleep(100);
        state = TdrExecutionState(Hung.hDevice);
        elapsed = GetTickCount() - start;
    } while ((state == D3DKMT_DEVICEEXECUTION_ACTIVE || state == D3DKMT_DEVICEEXECUTION_RESET) &&
             elapsed < TDR_WAIT_MS);
    ok(state == D3DKMT_DEVICEEXECUTION_HUNG,
       "device with a never-completing packet is in state %d after %lu ms\n", state, elapsed);

    ok(TdrWriteHeld(lock.pData, 0x2222), "the pointer of a lock held across the recovery faults\n");

unlock:
    unlock.hDevice = Hung.hDevice;
    unlock.hAllocation = hHeld;
    Unlock(&unlock);

cleanup:
    if (hHeld)
    {
        da.hDevice = Hung.hDevice;
        da.AllocationCount = 1;
        da.phAllocationList = &hHeld;
        DestroyAlloc(&da);
    }
    TdrTeardown(&Hung);
    CloseAdapter(hAdapter);
}

static PFND3DKMT_CREATECONTEXTVIRTUAL VaCreateContext;
static PFND3DKMT_SUBMITCOMMAND VaSubmit;
static PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2 VaCreateSync;
static PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT VaDestroySync;
static PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU VaWaitCpu;
static PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU VaSignalGpu;
static PFND3DKMT_CREATEPAGINGQUEUE VaCreateQueue;
static PFND3DKMT_DESTROYPAGINGQUEUE VaDestroyQueue;
static PFND3DKMT_MAPGPUVIRTUALADDRESS VaMap;
static PFND3DKMT_FREEGPUVIRTUALADDRESS VaFreeMap;

static BOOL TdrGpuVaRound(D3DKMT_HANDLE hAdapter, const char *When)
{
    D3DKMT_HANDLE hDevice, hAlloc[2] = {0}, hContext = 0, hFence = 0;
    D3DKMT_CREATEPAGINGQUEUE queue = {0};
    D3DGPU_VIRTUAL_ADDRESS va[2] = {0};
    volatile const UINT64 *completed = NULL;
    HANDLE event = NULL;
    UINT64 one = 1;
    BOOL Passed = FALSE;
    NTSTATUS status;
    DWORD result;
    UINT i;

    hDevice = CreateTestDevice(hAdapter);
    ok(hDevice != 0, "%s: CreateDevice failed\n", When);
    if (!hDevice)
        return FALSE;
    queue.hDevice = hDevice;
    queue.Priority = D3DDDI_PAGINGQUEUE_PRIORITY_NORMAL;
    status = VaCreateQueue(&queue);
    ok_succeeded(status, "%s: CreatePagingQueue: 0x%08lx\n", When, status);
    if (!NT_SUCCESS(status))
        goto cleanup;

    for (i = 0; i < 2; i++)
    {
        D3DDDI_ALLOCATIONINFO ai = {0};
        D3DKMT_CREATEALLOCATION ca = {0};
        D3DDDI_MAPGPUVIRTUALADDRESS map = {0};
        D3DKMT_LOCK2 lock = {0};
        D3DKMT_UNLOCK2 unlock = {0};

        ca.hDevice = hDevice;
        ca.NumAllocations = 1;
        ca.pAllocationInfo = &ai;
        status = CreateAlloc(&ca);
        ok_succeeded(status, "%s: CreateAllocation %u: 0x%08lx\n", When, i, status);
        if (!NT_SUCCESS(status))
            goto cleanup;
        hAlloc[i] = ai.hAllocation;
        map.hPagingQueue = queue.hPagingQueue;
        map.hAllocation = hAlloc[i];
        map.SizeInPages = 1;
        map.Protection.Write = 1;
        map.Protection.Execute = (i == 0);
        status = VaMap(&map);
        ok_succeeded(status, "%s: MapGpuVirtualAddress %u: 0x%08lx\n", When, i, status);
        if (!NT_SUCCESS(status))
            goto cleanup;
        va[i] = map.VirtualAddress;
        lock.hDevice = hDevice;
        lock.hAllocation = hAlloc[i];
        status = Lock(&lock);
        ok_succeeded(status, "%s: Lock %u: 0x%08lx\n", When, i, status);
        if (!NT_SUCCESS(status))
            goto cleanup;
        memset(lock.pData, 0, 4096);
        if (i == 0)
        {
            SOFTGPU_CMD *Cmd = lock.pData;

            Cmd->Magic = SOFTGPU_CMD_MAGIC;
            Cmd->Size = sizeof(*Cmd);
            Cmd->Op = SOFTGPU_CMD_OP_WAIT_FENCE;
            Cmd->FenceValue = 0;
        }
        unlock.hDevice = hDevice;
        unlock.hAllocation = hAlloc[i];
        Unlock(&unlock);
    }
    {
        D3DKMT_LOCK2 lock = {0};
        D3DKMT_UNLOCK2 unlock = {0};

        lock.hDevice = hDevice;
        lock.hAllocation = hAlloc[0];
        status = Lock(&lock);
        ok_succeeded(status, "%s: Lock of the command: 0x%08lx\n", When, status);
        if (!NT_SUCCESS(status))
            goto cleanup;
        ((SOFTGPU_CMD *)lock.pData)->FenceGpuVa = va[1];
        unlock.hDevice = hDevice;
        unlock.hAllocation = hAlloc[0];
        Unlock(&unlock);
    }
    {
        D3DKMT_CREATECONTEXTVIRTUAL c = {0};
        D3DKMT_CREATESYNCHRONIZATIONOBJECT2 s = {0};

        c.hDevice = hDevice;
        c.EngineAffinity = 1;
        status = VaCreateContext(&c);
        ok_succeeded(status, "%s: CreateContextVirtual: 0x%08lx\n", When, status);
        if (!NT_SUCCESS(status))
            goto cleanup;
        hContext = c.hContext;
        s.hDevice = hDevice;
        s.Info.Type = D3DDDI_MONITORED_FENCE;
        s.Info.MonitoredFence.EngineAffinity = 1;
        status = VaCreateSync(&s);
        ok_succeeded(status, "%s: CreateSynchronizationObject2: 0x%08lx\n", When, status);
        if (!NT_SUCCESS(status))
            goto cleanup;
        hFence = s.hSyncObject;
        completed = s.Info.MonitoredFence.FenceValueCPUVirtualAddress;
    }
    event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(event != NULL, "%s: CreateEvent failed\n", When);
    if (!event)
        goto cleanup;
    {
        D3DKMT_SUBMITCOMMAND cmd = {0};
        D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU sg = {0};
        D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU wc = {0};

        cmd.Commands = va[0];
        cmd.CommandLength = sizeof(SOFTGPU_CMD);
        cmd.BroadcastContextCount = 1;
        cmd.BroadcastContext[0] = hContext;
        status = VaSubmit(&cmd);
        ok_succeeded(status, "%s: SubmitCommand: 0x%08lx\n", When, status);
        if (!NT_SUCCESS(status))
            goto cleanup;
        sg.hContext = hContext;
        sg.ObjectCount = 1;
        sg.ObjectHandleArray = &hFence;
        sg.MonitoredFenceValueArray = &one;
        status = VaSignalGpu(&sg);
        ok_succeeded(status, "%s: SignalSynchronizationObjectFromGpu: 0x%08lx\n", When, status);
        if (!NT_SUCCESS(status))
            goto cleanup;
        wc.hDevice = hDevice;
        wc.ObjectCount = 1;
        wc.ObjectHandleArray = &hFence;
        wc.FenceValueArray = &one;
        wc.hAsyncEvent = event;
        status = VaWaitCpu(&wc);
        ok_succeeded(status, "%s: WaitForSynchronizationObjectFromCpu: 0x%08lx\n", When, status);
        if (!NT_SUCCESS(status))
            goto cleanup;
    }
    result = WaitForSingleObject(event, 5000);
    ok(result == WAIT_OBJECT_0 && completed && *completed == 1,
       "%s: work through GPU virtual addresses did not complete: wait=%lu fence=%I64u\n",
       When, result, completed ? *completed : 0);
    ok(TdrExecutionState(hDevice) == D3DKMT_DEVICEEXECUTION_ACTIVE,
       "%s: device is in state %d after work through GPU virtual addresses\n",
       When, TdrExecutionState(hDevice));
    Passed = result == WAIT_OBJECT_0 && completed && *completed == 1 &&
             TdrExecutionState(hDevice) == D3DKMT_DEVICEEXECUTION_ACTIVE;

cleanup:
    if (hContext)
    {
        D3DKMT_DESTROYCONTEXT x = {0};

        x.hContext = hContext;
        DestroyContext(&x);
    }
    if (hFence)
    {
        D3DKMT_DESTROYSYNCHRONIZATIONOBJECT x = {0};

        x.hSyncObject = hFence;
        VaDestroySync(&x);
    }
    for (i = 0; i < 2; i++)
    {
        if (va[i])
        {
            D3DKMT_FREEGPUVIRTUALADDRESS x = {0};

            x.hAdapter = hAdapter;
            x.BaseAddress = va[i];
            x.Size = 4096;
            VaFreeMap(&x);
        }
        if (hAlloc[i])
        {
            D3DKMT_DESTROYALLOCATION x = {0};

            x.hDevice = hDevice;
            x.phAllocationList = &hAlloc[i];
            x.AllocationCount = 1;
            DestroyAlloc(&x);
        }
    }
    if (queue.hPagingQueue)
    {
        D3DDDI_DESTROYPAGINGQUEUE x = {0};

        x.hPagingQueue = queue.hPagingQueue;
        VaDestroyQueue(&x);
    }
    if (event)
        CloseHandle(event);
    DestroyTestDevice(hDevice);
    return Passed;
}

START_TEST(softgpu_tdr_gpuva)
{
    static const ULONG HangOp = SOFTGPU_CMD_OP_WAIT_FENCE;
    static const UINT64 HangValue = 2;
    D3DKMT_HANDLE hAdapter;
    TDR_CONTEXT Hung = {0};
    D3DKMT_DEVICEEXECUTION_STATE state = D3DKMT_DEVICEEXECUTION_ACTIVE;
    DWORD start, elapsed;
    NTSTATUS status;

    QueryAdapter = (PFND3DKMT_QUERYADAPTERINFO)LoadD3DKMTProc("D3DKMTQueryAdapterInfo");
    CreateDevice = (PFND3DKMT_CREATEDEVICE)LoadD3DKMTProc("D3DKMTCreateDevice");
    CreateContext = (PFND3DKMT_CREATECONTEXT)LoadD3DKMTProc("D3DKMTCreateContext");
    DestroyContext = (PFND3DKMT_DESTROYCONTEXT)LoadD3DKMTProc("D3DKMTDestroyContext");
    Render = (PFND3DKMT_RENDER)LoadD3DKMTProc("D3DKMTRender");
    CreateAlloc = (PFND3DKMT_CREATEALLOCATION)LoadD3DKMTProc("D3DKMTCreateAllocation");
    DestroyAlloc = (PFND3DKMT_DESTROYALLOCATION)LoadD3DKMTProc("D3DKMTDestroyAllocation");
    Lock = (PFND3DKMT_LOCK2)LoadD3DKMTProc("D3DKMTLock2");
    Unlock = (PFND3DKMT_UNLOCK2)LoadD3DKMTProc("D3DKMTUnlock2");
    WaitLock = (PFND3DKMT_LOCK)LoadD3DKMTProc("D3DKMTLock");
    WaitUnlock = (PFND3DKMT_UNLOCK)LoadD3DKMTProc("D3DKMTUnlock");
    GetState = (PFND3DKMT_GETDEVICESTATE)LoadD3DKMTProc("D3DKMTGetDeviceState");
    VaCreateContext = (PFND3DKMT_CREATECONTEXTVIRTUAL)LoadD3DKMTProc("D3DKMTCreateContextVirtual");
    VaSubmit = (PFND3DKMT_SUBMITCOMMAND)LoadD3DKMTProc("D3DKMTSubmitCommand");
    VaCreateSync = (PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2)LoadD3DKMTProc("D3DKMTCreateSynchronizationObject2");
    VaDestroySync = (PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT)LoadD3DKMTProc("D3DKMTDestroySynchronizationObject");
    VaWaitCpu = (PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU)LoadD3DKMTProc("D3DKMTWaitForSynchronizationObjectFromCpu");
    VaSignalGpu = (PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU)LoadD3DKMTProc("D3DKMTSignalSynchronizationObjectFromGpu");
    VaCreateQueue = (PFND3DKMT_CREATEPAGINGQUEUE)LoadD3DKMTProc("D3DKMTCreatePagingQueue");
    VaDestroyQueue = (PFND3DKMT_DESTROYPAGINGQUEUE)LoadD3DKMTProc("D3DKMTDestroyPagingQueue");
    VaMap = (PFND3DKMT_MAPGPUVIRTUALADDRESS)LoadD3DKMTProc("D3DKMTMapGpuVirtualAddress");
    VaFreeMap = (PFND3DKMT_FREEGPUVIRTUALADDRESS)LoadD3DKMTProc("D3DKMTFreeGpuVirtualAddress");
    if (!QueryAdapter || !CreateDevice || !CreateContext || !DestroyContext || !Render || !CreateAlloc ||
        !DestroyAlloc || !Lock || !Unlock || !WaitLock || !WaitUnlock || !GetState || !VaCreateContext ||
        !VaSubmit || !VaCreateSync || !VaDestroySync || !VaWaitCpu || !VaSignalGpu || !VaCreateQueue ||
        !VaDestroyQueue || !VaMap || !VaFreeMap)
    {
        skip("GPU virtual address entry points not exported\n");
        return;
    }

    hAdapter = OpenAdapterFromDisplay1();
    if (!hAdapter)
    {
        skip("No adapter on \\\\.\\DISPLAY1\n");
        return;
    }
    if (!IsSoftGpu(hAdapter))
    {
        skip("This test requires the LiberNT software GPU\n");
        goto cleanup;
    }

    if (!TdrGpuVaRound(hAdapter, "before the reset"))
        goto cleanup;

    if (!TdrSetup(hAdapter, &Hung))
        goto cleanup;
    if (!TdrSignalAndWait(&Hung, 1))
        goto cleanup;
    status = TdrRenderFences(&Hung, &HangOp, &HangValue, 1);
    ok_succeeded(status, "Render of the unsatisfiable wait: 0x%08lx\n", status);
    if (!NT_SUCCESS(status))
        goto cleanup;
    start = GetTickCount();
    do
    {
        Sleep(100);
        state = TdrExecutionState(Hung.hDevice);
        elapsed = GetTickCount() - start;
    } while ((state == D3DKMT_DEVICEEXECUTION_ACTIVE || state == D3DKMT_DEVICEEXECUTION_RESET) &&
             elapsed < TDR_WAIT_MS);
    ok(state == D3DKMT_DEVICEEXECUTION_HUNG,
       "device with a never-completing packet is in state %d after %lu ms\n", state, elapsed);
    if (state != D3DKMT_DEVICEEXECUTION_HUNG)
        goto cleanup;

    TdrGpuVaRound(hAdapter, "after the reset");

cleanup:
    TdrTeardown(&Hung);
    CloseAdapter(hAdapter);
}
