/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A waiting GPU virtual address update ignores what was freed, does the rest and signals its fence
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define DxgkGpuVaFlushPageTableUpdates GpuVaDriverFlush
#include "drivers/directx/dxgkrnl/gpuva.c"
#undef DxgkGpuVaFlushPageTableUpdates
#include <hostrt.h>

#define LEVELS 4
#define INDEX_BITS 9
#define TABLES 64
#define UNIT 0x10000ULL
#define RANGE_UNITS 4
#define TEST_FENCE 0x40

static DECLSPEC_ALIGN(4096) UCHAR Tables[TABLES][PAGE_SIZE];
static ULONG TablesUsed;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_PROCESS Process;
static DXGKRNL_DEVICE Device;
static DXGKRNL_CONTEXT Context;
static DXGKVMM_ALLOCATION Allocation;
static LONG References;
static UCHAR FenceObject[64];
static UINT64 Signalled;
static ULONG SignalCount;
static PDXGKRNL_FENCE_WAIT ArmedWait;
static PDXGK_SYNC_WAIT_CORE_COMPLETION ArmedRoutine;
static PVOID ArmedContext;

PVOID NTAPI
MmAllocateContiguousMemorySpecifyCache(SIZE_T Bytes, PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High, PHYSICAL_ADDRESS Boundary,
                                       MEMORY_CACHING_TYPE CacheType)
{
    HOST_CHECK(Bytes == PAGE_SIZE && TablesUsed < TABLES);
    return Tables[TablesUsed++];
}

PHYSICAL_ADDRESS NTAPI
MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = (LONGLONG)(ULONG_PTR)Address;
    return Physical;
}

NTSTATUS
DxgkVidMmAcquireGpuVaBindingReferences(HANDLE Handle, PDXGKRNL_ADAPTER a, PDXGKRNL_PROCESS p, PDXGKVMM_ALLOCATION *Logical, PDXGKVMM_ALLOCATION *Backing)
{
    HOST_CHECK(a == &Adapter && p == &Process);
    References += 2;
    *Logical = *Backing = &Allocation;
    return STATUS_SUCCESS;
}

VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION a) { References--; }
VOID DxgkVidMmDereferenceLogicalAllocation(PDXGKVMM_ALLOCATION a) { References--; }
BOOLEAN DxgkPagingOperationSupported(PDXGKRNL_ADAPTER a, DXGKRNL_PAGING_OP_TYPE Type) { return FALSE; }
NTSTATUS DxgkGpuVaFlushPageTableUpdates(PDXGKRNL_PROCESS p) { return STATUS_SUCCESS; }
BOOLEAN DxgkReferenceDevice(PDXGKRNL_DEVICE d) { return TRUE; }
VOID DxgkDereferenceDevice(PDXGKRNL_DEVICE d) { }
BOOLEAN DxgkIsProcessExiting(PEPROCESS p) { return FALSE; }
LONG_PTR FASTCALL ObfReferenceObject(PVOID Object) { return 1; }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { return 1; }
PEPROCESS NTAPI IoGetCurrentProcess(VOID) { return (PEPROCESS)&Process; }
VOID NTAPI KeStackAttachProcess(PRKPROCESS p, PRKAPC_STATE ApcState) { }
VOID NTAPI KeUnstackDetachProcess(PRKAPC_STATE ApcState) { }
VOID NTAPI DxgkSyncObjectDereferenceUpdateFence(PVOID Object) { HOST_CHECK(Object == (PVOID)FenceObject); }

VOID NTAPI
ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType)
{
    WorkItem->WorkerRoutine(WorkItem->Parameter);
}

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == &Device.GpuVaUpdateQueue.Room);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
DxgkSyncObjectReferenceUpdateFence(PDXGKRNL_DEVICE d, D3DKMT_HANDLE hSyncObject, BOOLEAN Wait, PVOID *Object)
{
    HOST_CHECK(hSyncObject == TEST_FENCE);
    *Object = FenceObject;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
DxgkSyncObjectSignalUpdateFence(PVOID Object, UINT64 FenceValue)
{
    Signalled = FenceValue;
    SignalCount++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
DxgkSyncObjectArmFenceWait(PDXGKRNL_DEVICE d, PVOID Object, UINT64 FenceValue, PDXGKRNL_FENCE_WAIT Wait, PDXGK_SYNC_WAIT_CORE_COMPLETION CompletionRoutine,
                           PVOID CompletionContext, PBOOLEAN Reached)
{
    RtlZeroMemory(Wait, sizeof(*Wait));
    Wait->Object = Object;
    InitializeListHead(&Wait->CoreRequest.RegistryEntry);
    ArmedWait = Wait;
    ArmedRoutine = CompletionRoutine;
    ArmedContext = CompletionContext;
    *Reached = FALSE;
    return STATUS_SUCCESS;
}

static VOID
Start(VOID)
{
    ULONG i;

    RtlZeroMemory(&Process, sizeof(Process));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(Tables, sizeof(Tables));
    TablesUsed = 0;
    SignalCount = 0;
    Signalled = 0;
    ArmedRoutine = NULL;
    Adapter.PageTableLevelsValid = TRUE;
    Adapter.GpuMmuCapsValid = TRUE;
    Adapter.GpuMmuCaps.PageTableUpdateMode = DXGK_PAGETABLEUPDATE_CPU_VIRTUAL;
    Adapter.GpuMmuCaps.PageTableLevelCount = LEVELS;
    Adapter.GpuMmuCaps.VirtualAddressBitCount = 48;
    for (i = 0; i < LEVELS; i++)
    {
        Adapter.PageTableLevels[i].PageTableIndexBitCount = INDEX_BITS;
        Adapter.PageTableLevels[i].PageTableSizeInBytes = PAGE_SIZE;
    }
    Process.Adapter = &Adapter;
    Process.GpuVaPageTableBudget = 1ULL << 30;
    InitializeListHead(&Process.GpuVaPinList);
    InitializeListHead(&Process.GpuVaPageTableList);
    InitializeListHead(&Process.GpuVaChangedTableList);
    ExInitializeFastMutex(&Process.GpuVaLock);
    GpuVaInitializeRanges(&Process);
    Device.Adapter = &Adapter;
    Device.ProcessRecord = &Process;
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    Context.Device = &Device;
    DxgkGpuVaUpdateQueueInitialize(&Device.GpuVaUpdateQueue);
    RtlZeroMemory(&Allocation, sizeof(Allocation));
    Allocation.Adapter = &Adapter;
    Allocation.Alignment = PAGE_SIZE;
    Allocation.Size = RANGE_UNITS * UNIT;
    Allocation.SystemMemory = (PVOID)(ULONG_PTR)0x40000000;
}

/* One operation maps each unit of the range at Address. */
static NTSTATUS
QueueMaps(D3DGPU_VIRTUAL_ADDRESS Address, UINT64 Value)
{
    D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION Operations[RANGE_UNITS];
    ULONG i;

    RtlZeroMemory(Operations, sizeof(Operations));
    for (i = 0; i < RANGE_UNITS; i++)
    {
        Operations[i].OperationType = D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP;
        Operations[i].Map.BaseAddress = Address + i * UNIT;
        Operations[i].Map.SizeInBytes = UNIT;
        Operations[i].Map.hAllocation = 1;
        Operations[i].Map.AllocationOffsetInBytes = i * UNIT;
        Operations[i].Map.AllocationSizeInBytes = UNIT;
    }
    return DxgkGpuVaSubmitUpdate(&Device, &Context, TEST_FENCE, Value, FALSE, Operations, RANGE_UNITS, UserMode);
}

static VOID
TestFreed(PCSTR Name, ULONG FirstUnit, ULONG Units, BOOLEAN Replace, ULONG MappedUnits)
{
    D3DGPU_VIRTUAL_ADDRESS Address = 0, Replacement = 0;

    Start();
    HOST_CHECK(DxgkGpuVaReserve(&Process, 0, 0, 0, RANGE_UNITS * UNIT, D3DDDIGPUVIRTUALADDRESS_RESERVE_NO_ACCESS, 0, &Address) == STATUS_SUCCESS);
    HOST_CHECK_MSG(QueueMaps(Address, 9) == STATUS_SUCCESS, "%s: the update was refused", Name);
    HOST_CHECK(ArmedRoutine != NULL && SignalCount == 0 && Process.GpuVaTotalMapped == 0);
    if (ArmedRoutine == NULL)
        return;
    if (Units != 0)
        HOST_CHECK(DxgkGpuVaFree(&Process, Address + FirstUnit * UNIT, Units * UNIT) == STATUS_SUCCESS);
    if (Replace)
        HOST_CHECK(DxgkGpuVaReserve(&Process, Address, 0, 0, RANGE_UNITS * UNIT, D3DDDIGPUVIRTUALADDRESS_RESERVE_NO_ACCESS, 0, &Replacement) == STATUS_SUCCESS && Replacement == Address);
    ArmedRoutine(&ArmedWait->CoreRequest, STATUS_SUCCESS, ArmedContext);
    HOST_CHECK_MSG(SignalCount == 1 && Signalled == 10, "%s: the update signalled %u times, last value %llu", Name, SignalCount, Signalled);
    HOST_CHECK_MSG(Process.GpuVaTotalMapped == MappedUnits * UNIT, "%s: %llu bytes are mapped, expected %u units", Name, Process.GpuVaTotalMapped, MappedUnits);
    HOST_CHECK(IsListEmpty(&Device.GpuVaUpdateQueue.Pending) && Device.GpuVaUpdateQueue.QueuedOperations == 0);
}

/* The first operation uses a unit that is freed while the update waits, the second maps a unit that stays. */
static VOID
TestOperation(PCSTR Name, D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION_TYPE Type, ULONG FreedUnit)
{
    D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION Operations[2];
    D3DGPU_VIRTUAL_ADDRESS Address = 0;

    Start();
    HOST_CHECK(DxgkGpuVaReserve(&Process, 0, 0, 0, RANGE_UNITS * UNIT, D3DDDIGPUVIRTUALADDRESS_RESERVE_NO_ACCESS, 0, &Address) == STATUS_SUCCESS);
    RtlZeroMemory(Operations, sizeof(Operations));
    Operations[0].OperationType = Type;
    switch (Type)
    {
        case D3DDDI_UPDATEGPUVIRTUALADDRESS_UNMAP:
            Operations[0].Unmap.BaseAddress = Address;
            Operations[0].Unmap.SizeInBytes = UNIT;
            Operations[0].Unmap.Protection.NoAccess = 1;
            break;
        case D3DDDI_UPDATEGPUVIRTUALADDRESS_COPY:
            Operations[0].Copy.SourceAddress = Address;
            Operations[0].Copy.SizeInBytes = UNIT;
            Operations[0].Copy.DestAddress = Address + UNIT;
            break;
        default:
            HOST_CHECK(Type == D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP_PROTECT);
            Operations[0].MapProtect.BaseAddress = Address;
            Operations[0].MapProtect.SizeInBytes = UNIT;
            Operations[0].MapProtect.hAllocation = 1;
            Operations[0].MapProtect.AllocationSizeInBytes = UNIT;
            Operations[0].MapProtect.Protection.Write = 1;
            break;
    }
    Operations[1].OperationType = D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP;
    Operations[1].Map.BaseAddress = Address + 3 * UNIT;
    Operations[1].Map.SizeInBytes = UNIT;
    Operations[1].Map.hAllocation = 1;
    Operations[1].Map.AllocationSizeInBytes = UNIT;
    HOST_CHECK_MSG(DxgkGpuVaSubmitUpdate(&Device, &Context, TEST_FENCE, 9, FALSE, Operations, 2, UserMode) == STATUS_SUCCESS, "%s: the update was refused", Name);
    HOST_CHECK(ArmedRoutine != NULL && SignalCount == 0);
    if (ArmedRoutine == NULL)
        return;
    HOST_CHECK(DxgkGpuVaFree(&Process, Address + FreedUnit * UNIT, UNIT) == STATUS_SUCCESS);
    ArmedRoutine(&ArmedWait->CoreRequest, STATUS_SUCCESS, ArmedContext);
    HOST_CHECK_MSG(SignalCount == 1 && Signalled == 10, "%s: the update signalled %u times, last value %llu", Name, SignalCount, Signalled);
    HOST_CHECK_MSG(Process.GpuVaTotalMapped == UNIT, "%s: %llu bytes are mapped, expected one unit", Name, Process.GpuVaTotalMapped);
}

int
main(void)
{
    TestFreed("kept", 0, 0, FALSE, 4);
    TestFreed("freed", 0, RANGE_UNITS, FALSE, 0);
    TestFreed("start freed", 0, 1, FALSE, 3);
    TestFreed("middle freed", 1, 2, FALSE, 2);
    TestFreed("replaced", 0, RANGE_UNITS, TRUE, 0);
    TestOperation("unmap", D3DDDI_UPDATEGPUVIRTUALADDRESS_UNMAP, 0);
    TestOperation("protect", D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP_PROTECT, 0);
    TestOperation("copy source", D3DDDI_UPDATEGPUVIRTUALADDRESS_COPY, 0);
    TestOperation("copy target", D3DDDI_UPDATEGPUVIRTUALADDRESS_COPY, 1);
    return HOST_CHECK_DONE();
}
