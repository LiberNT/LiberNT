/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tiles mapped in a reserved range get the driver protection of the reservation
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

#define RESERVED 0x22
#define PROTECTED 0x77

static VOID
Run(PCSTR Name, D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION *Operation)
{
    ULONG Before = SignalCount;

    ArmedRoutine = NULL;
    HOST_CHECK_MSG(DxgkGpuVaSubmitUpdate(&Device, &Context, TEST_FENCE, 9, FALSE, Operation, 1, UserMode) == STATUS_SUCCESS, "%s: the update was refused", Name);
    HOST_CHECK(ArmedRoutine != NULL && SignalCount == Before);
    if (ArmedRoutine != NULL)
        ArmedRoutine(&ArmedWait->CoreRequest, STATUS_SUCCESS, ArmedContext);
    HOST_CHECK(SignalCount == Before + 1);
}

static VOID
CheckUnit(PCSTR Name, D3DGPU_VIRTUAL_ADDRESS Address, DXGKRNL_GPUVA_STATE State, UINT64 DriverProtection)
{
    PDXGKRNL_GPUVA_RANGE Range = GpuVaFindOverlapping(&Process, Address, UNIT);

    HOST_CHECK(Range != NULL && Range->GpuVirtualAddress <= Address && Range->GpuVirtualAddress + Range->SizeInBytes >= Address + UNIT);
    if (Range == NULL)
        return;
    HOST_CHECK_MSG(Range->State == State, "%s: state %u, expected %u", Name, Range->State, State);
    HOST_CHECK_MSG(Range->DriverProtection == DriverProtection, "%s: driver protection 0x%llx, expected 0x%llx", Name, Range->DriverProtection, DriverProtection);
}

static VOID
MapUnit(PCSTR Name, D3DGPU_VIRTUAL_ADDRESS Address)
{
    D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION Operation;

    RtlZeroMemory(&Operation, sizeof(Operation));
    Operation.OperationType = D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP;
    Operation.Map.BaseAddress = Address;
    Operation.Map.SizeInBytes = UNIT;
    Operation.Map.hAllocation = 1;
    Operation.Map.AllocationSizeInBytes = UNIT;
    Run(Name, &Operation);
}

static VOID
UnmapUnit(PCSTR Name, D3DGPU_VIRTUAL_ADDRESS Address, BOOLEAN Zero)
{
    D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION Operation;

    RtlZeroMemory(&Operation, sizeof(Operation));
    Operation.OperationType = D3DDDI_UPDATEGPUVIRTUALADDRESS_UNMAP;
    Operation.Unmap.BaseAddress = Address;
    Operation.Unmap.SizeInBytes = UNIT;
    Operation.Unmap.Protection.Zero = Zero;
    Operation.Unmap.Protection.NoAccess = !Zero;
    Run(Name, &Operation);
}

static VOID
TestTiles(UINT64 Reserved)
{
    D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION Operation;
    D3DGPU_VIRTUAL_ADDRESS Address = 0, Target = 0;

    Start();
    HOST_CHECK(DxgkGpuVaReserve(&Process, 0, 0, 0, RANGE_UNITS * UNIT, D3DDDIGPUVIRTUALADDRESS_RESERVE_NO_ACCESS, Reserved, &Address) == STATUS_SUCCESS);
    HOST_CHECK(DxgkGpuVaReserve(&Process, 0, 0, 0, RANGE_UNITS * UNIT, D3DDDIGPUVIRTUALADDRESS_RESERVE_NO_ACCESS, 0, &Target) == STATUS_SUCCESS);

    MapUnit("map", Address);
    CheckUnit("map", Address, GpuVaStateMapped, Reserved);

    RtlZeroMemory(&Operation, sizeof(Operation));
    Operation.OperationType = D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP_PROTECT;
    Operation.MapProtect.BaseAddress = Address + UNIT;
    Operation.MapProtect.SizeInBytes = UNIT;
    Operation.MapProtect.hAllocation = 1;
    Operation.MapProtect.AllocationSizeInBytes = UNIT;
    Operation.MapProtect.Protection.Write = 1;
    Operation.MapProtect.DriverProtection = PROTECTED;
    Run("protect", &Operation);
    CheckUnit("protect", Address + UNIT, GpuVaStateMapped, PROTECTED);
    CheckUnit("before the protected unit", Address, GpuVaStateMapped, Reserved);

    MapUnit("map after protect", Address + 2 * UNIT);
    CheckUnit("map after protect", Address + 2 * UNIT, GpuVaStateMapped, Reserved);

    RtlZeroMemory(&Operation, sizeof(Operation));
    Operation.OperationType = D3DDDI_UPDATEGPUVIRTUALADDRESS_COPY;
    Operation.Copy.SourceAddress = Address;
    Operation.Copy.SizeInBytes = 2 * UNIT;
    Operation.Copy.DestAddress = Target;
    Run("copy", &Operation);
    CheckUnit("copy", Target, GpuVaStateMapped, Reserved);
    CheckUnit("copy of a protected unit", Target + UNIT, GpuVaStateMapped, PROTECTED);
    MapUnit("map beside a copy", Target + 2 * UNIT);
    CheckUnit("map beside a copy", Target + 2 * UNIT, GpuVaStateMapped, 0);
    MapUnit("map over a copy", Target + UNIT);
    CheckUnit("map over a copy", Target + UNIT, GpuVaStateMapped, 0);

    UnmapUnit("unmap to zero", Address + UNIT, TRUE);
    CheckUnit("unmap to zero", Address + UNIT, GpuVaStateReserved, Reserved);
    UnmapUnit("unmap", Address, FALSE);
    CheckUnit("unmap", Address, GpuVaStateReserved, 0);
    MapUnit("map again", Address);
    CheckUnit("map again", Address, GpuVaStateMapped, Reserved);
}

int
main(void)
{
    TestTiles(RESERVED);
    TestTiles(0);
    return HOST_CHECK_DONE();
}
