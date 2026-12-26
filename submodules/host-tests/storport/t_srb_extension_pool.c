/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An adapter starts with the SRB extensions that fit in memory and keeps some for its own requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/storport/dma.c"
#include "drivers/storage/port/storport/pdo.c"
#include "drivers/storage/port/storport/fdo.c"
#include <hostrt.h>
#include <string.h>

#define EXTENSION_BYTES (4 * PAGE_SIZE + 100)
#define EXTENSION_STRIDE (5 * PAGE_SIZE)
#define REQUESTS 1000
/* A logical unit reset and an adapter PnP request can be outstanding together */
#define RESERVED 2
#define MAX_BUFFERS 4096

/* The memory the HAL can hand out: LargestRun bytes in one piece, FreeBytes in all */
static SIZE_T LargestRun, FreeBytes;
static ULONG LiveBuffers, BadFrees;
static ULONGLONG NextLogical;

static struct
{
    PVOID VirtualAddress;
    ULONGLONG Logical;
    ULONG Length;
} Buffers[MAX_BUFFERS];

static PVOID NTAPI TestAllocateCommonBuffer(PDMA_ADAPTER Adapter, ULONG Length, PPHYSICAL_ADDRESS LogicalAddress,
                                            BOOLEAN CacheEnabled)
{
    ULONG Index;

    if (Length > LargestRun || Length > FreeBytes)
        return NULL;
    for (Index = 0; Index < MAX_BUFFERS && Buffers[Index].VirtualAddress; Index++)
        ;
    if (Index == MAX_BUFFERS)
        HostFail("too many common buffers");
    Buffers[Index].VirtualAddress = aligned_alloc(PAGE_SIZE, ROUND_TO_PAGES(Length));
    Buffers[Index].Logical = NextLogical;
    Buffers[Index].Length = Length;
    LogicalAddress->QuadPart = NextLogical;
    /* No two buffers are adjacent for the device */
    NextLogical += ROUND_TO_PAGES(Length) + PAGE_SIZE;
    FreeBytes -= Length;
    LiveBuffers++;
    return Buffers[Index].VirtualAddress;
}

static VOID NTAPI TestFreeCommonBuffer(PDMA_ADAPTER Adapter, ULONG Length, PHYSICAL_ADDRESS LogicalAddress,
                                       PVOID VirtualAddress, BOOLEAN CacheEnabled)
{
    ULONG Index;

    for (Index = 0; Index < MAX_BUFFERS; Index++)
    {
        if (VirtualAddress && Buffers[Index].VirtualAddress == VirtualAddress)
            break;
    }
    if (Index == MAX_BUFFERS || Buffers[Index].Length != Length ||
        Buffers[Index].Logical != (ULONGLONG)LogicalAddress.QuadPart)
    {
        BadFrees++;
        return;
    }
    free(VirtualAddress);
    RtlZeroMemory(&Buffers[Index], sizeof(Buffers[Index]));
    FreeBytes += Length;
    LiveBuffers--;
}

static VOID NTAPI TestPutDmaAdapter(PDMA_ADAPTER Adapter)
{
}

static DMA_OPERATIONS Operations = { .Size = sizeof(DMA_OPERATIONS), .PutDmaAdapter = TestPutDmaAdapter,
    .AllocateCommonBuffer = TestAllocateCommonBuffer, .FreeCommonBuffer = TestFreeCommonBuffer };
static DMA_ADAPTER Adapter = { .Version = 1, .Size = sizeof(DMA_ADAPTER), .DmaOperations = &Operations };

static PFDO_DEVICE_EXTENSION CreateAdapter(SIZE_T Run, SIZE_T Free)
{
    PFDO_DEVICE_EXTENSION Fdo = aligned_alloc(64, (sizeof(*Fdo) + 63) & ~(SIZE_T)63);

    RtlZeroMemory(Fdo, sizeof(*Fdo));
    Fdo->ExtensionType = FdoExtension;
    Fdo->DmaAdapter = Fdo->CommonBufferAdapter = &Adapter;
    InitializeListHead(&Fdo->DmaBuffers);
    KeInitializeSpinLock(&Fdo->DmaBufferLock);
    Fdo->Miniport.PortConfig.SrbExtensionSize = EXTENSION_BYTES;
    Fdo->Miniport.PortConfig.MaxNumberOfIO = REQUESTS;
    LargestRun = Run;
    FreeBytes = Free;
    NextLogical = 0x100000;
    return Fdo;
}

static int CompareAddresses(const void *Left, const void *Right)
{
    ULONG_PTR A = *(const ULONG_PTR *)Left, B = *(const ULONG_PTR *)Right;

    return A < B ? -1 : A > B;
}

/* Every request the port lets through, and each of its own, has an extension that is one run for the device */
static VOID CheckExtensions(PFDO_DEVICE_EXTENSION Fdo, ULONG Expected, PCSTR Name)
{
    static ULONG_PTR Addresses[REQUESTS + RESERVED + 1];
    ULONG Count = 0, Overlaps = 0, Unaligned = 0, Split = 0, Index, Length;
    PHYSICAL_ADDRESS First, Last;
    PSLIST_ENTRY Entry;

    while (Count < RTL_NUMBER_OF(Addresses) && (Entry = InterlockedPopEntrySList(&Fdo->FreeSrbExtensions)) != NULL)
        Addresses[Count++] = (ULONG_PTR)Entry;
    for (Index = 0; Index < Count; Index++)
    {
        PUCHAR Extension = (PUCHAR)Addresses[Index];

        Unaligned += BYTE_OFFSET(Extension) != 0;
        if (!PortGetDmaAddress(Fdo, Extension, &First, &Length) || Length < EXTENSION_BYTES ||
            !PortGetDmaAddress(Fdo, Extension + EXTENSION_BYTES - 1, &Last, &Length) ||
            Last.QuadPart - First.QuadPart != EXTENSION_BYTES - 1)
            Split++;
        else
            memset(Extension, 0xA5, EXTENSION_BYTES);
    }
    qsort(Addresses, Count, sizeof(Addresses[0]), CompareAddresses);
    for (Index = 1; Index < Count; Index++)
        Overlaps += Addresses[Index] - Addresses[Index - 1] < EXTENSION_BYTES;

    HOST_CHECK_MSG(Count == Expected + RESERVED, "%s: %u extensions, expected %u", Name, Count, Expected + RESERVED);
    HOST_CHECK_MSG(Fdo->RequestLimit == Expected, "%s: limit %u, expected %u", Name, Fdo->RequestLimit, Expected);
    HOST_CHECK_MSG(Unaligned == 0, "%s: %u extensions are not page aligned", Name, Unaligned);
    HOST_CHECK_MSG(Split == 0, "%s: %u extensions are not one run", Name, Split);
    HOST_CHECK_MSG(Overlaps == 0, "%s: %u extensions overlap", Name, Overlaps);
}

static VOID ReleaseAdapter(PFDO_DEVICE_EXTENSION Fdo, PCSTR Name)
{
    PortReleaseDma(Fdo);
    HOST_CHECK_MSG(LiveBuffers == 0, "%s: %u buffers leaked", Name, LiveBuffers);
    HOST_CHECK_MSG(BadFrees == 0, "%s: %u buffers freed with other values", Name, BadFrees);
    free(Fdo);
}

static VOID CheckStart(SIZE_T Run, SIZE_T Free, ULONG Expected, PCSTR Name)
{
    PFDO_DEVICE_EXTENSION Fdo = CreateAdapter(Run, Free);
    NTSTATUS Status = PortFdoInitializeRequestPools(Fdo);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: status 0x%lx", Name, (unsigned long)Status);
    HOST_CHECK_MSG(Fdo->RequestPoolsReady, "%s: the pools are not ready", Name);
    CheckExtensions(Fdo, Expected, Name);
    ReleaseAdapter(Fdo, Name);
}

static VOID CheckNoMemoryThenRetry(VOID)
{
    PFDO_DEVICE_EXTENSION Fdo = CreateAdapter(EXTENSION_STRIDE - PAGE_SIZE,
                                              (SIZE_T)(REQUESTS + RESERVED) * EXTENSION_STRIDE);
    NTSTATUS Status = PortFdoInitializeRequestPools(Fdo);

    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "no run: status 0x%lx", (unsigned long)Status);
    HOST_CHECK(!Fdo->RequestPoolsReady);
    HOST_CHECK(LiveBuffers == 0);
    HOST_CHECK(IsListEmpty(&Fdo->DmaBuffers));

    LargestRun = EXTENSION_STRIDE;
    Status = PortFdoInitializeRequestPools(Fdo);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "retry: status 0x%lx", (unsigned long)Status);
    CheckExtensions(Fdo, REQUESTS, "retry");
    ReleaseAdapter(Fdo, "retry");
}

static VOID CheckOnlyReserveFits(VOID)
{
    PFDO_DEVICE_EXTENSION Fdo = CreateAdapter(EXTENSION_STRIDE, RESERVED * EXTENSION_STRIDE);
    NTSTATUS Status = PortFdoInitializeRequestPools(Fdo);

    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "only the reserve: status 0x%lx", (unsigned long)Status);
    HOST_CHECK(!Fdo->RequestPoolsReady);
    ReleaseAdapter(Fdo, "only the reserve");
}

static VOID CheckTooLarge(VOID)
{
    PFDO_DEVICE_EXTENSION Fdo = CreateAdapter(MAXULONG, MAXULONG);
    NTSTATUS Status;

    Fdo->Miniport.PortConfig.SrbExtensionSize = 0x60000000;
    Fdo->Miniport.PortConfig.MaxNumberOfIO = 1;
    Status = PortFdoInitializeRequestPools(Fdo);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "too large: status 0x%lx", (unsigned long)Status);
    HOST_CHECK(!Fdo->RequestPoolsReady);
    ReleaseAdapter(Fdo, "too large");
}

static DEVICE_OBJECT AdapterDevice, UnitDevice;
static PDO_DEVICE_EXTENSION Unit;
static HW_INITIALIZATION_DATA InitData;
static PIRP Requests[REQUESTS + 1], PnpIrps[2], ResetIrp;
static SCSI_REQUEST_BLOCK RequestSrbs[REQUESTS + 1];
static ULONG Sent, SentResets, SentPnp, BuiltPnp, BusResets, BareRequests;
static BOOLEAN AbandonReset, PnpDuringReset;

static VOID FinishRequest(PIRP Irp)
{
    PSTOR_SRB_CONTEXT Context = PortGetSrbContext(Irp);

    if (!PortFdoClaimRequest(Context, FALSE))
        HostFail("request %p completed twice", (void *)Irp);
    Context->LegacySrb->SrbStatus = SRB_STATUS_SUCCESS;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    PortFreeSrbContext(Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

/* The miniport holds what it gets, except the adapter PnP request */
BOOLEAN MiniportBuildIo(PMINIPORT Miniport, PSCSI_REQUEST_BLOCK Srb)
{
    BareRequests += Srb->SrbExtension == NULL;
    if (Srb->Function == SRB_FUNCTION_RESET_LOGICAL_UNIT)
    {
        SentResets++;
        ResetIrp = Srb->OriginalRequest;
    }
    else if (Srb->Function == SRB_FUNCTION_PNP)
    {
        SentPnp++;
        FinishRequest(((PSCSI_PNP_REQUEST_BLOCK)Srb)->OriginalRequest);
    }
    else
    {
        Sent++;
    }
    return FALSE;
}

BOOLEAN MiniportStartIo(PMINIPORT Miniport, PSCSI_REQUEST_BLOCK Srb)
{
    HostFail("request %p was held in HwBuildIo", (void *)Srb);
    return FALSE;
}

ULONG PortAcquireSpinLock(PFDO_DEVICE_EXTENSION DeviceExtension, STOR_SPINLOCK SpinLock, PVOID LockContext,
                          PSTOR_LOCK_HANDLE LockHandle)
{
    return STOR_STATUS_SUCCESS;
}

VOID PortReleaseSpinLock(PFDO_DEVICE_EXTENSION DeviceExtension, PSTOR_LOCK_HANDLE LockHandle)
{
}

VOID NTAPI ExAcquireSpinLockExclusiveAtDpcLevel(PEX_SPIN_LOCK SpinLock)
{
    HOST_CHECK(*SpinLock == 0);
    *SpinLock = 1;
}

VOID NTAPI ExReleaseSpinLockExclusiveFromDpcLevel(PEX_SPIN_LOCK SpinLock)
{
    HOST_CHECK(*SpinLock == 1);
    *SpinLock = 0;
}

static BOOLEAN NTAPI TestResetBus(PVOID DeviceExtension, ULONG PathId)
{
    BusResets++;
    return TRUE;
}

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer,
                                         ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength,
                                         BOOLEAN InternalDeviceIoControl, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);

    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    PnpIrps[BuiltPnp++] = Irp;
    return Irp;
}

/* The reset worker waits here: the surprise removal runs meanwhile, then the miniport finishes the reset or never does */
NTSTATUS NTAPI KeWaitForMultipleObjects(ULONG Count, PVOID Object[], WAIT_TYPE WaitType, KWAIT_REASON WaitReason,
                                        KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout,
                                        PKWAIT_BLOCK WaitBlockArray)
{
    PIRP Irp = ResetIrp;

    if (PnpDuringReset)
    {
        PnpDuringReset = FALSE;
        PortFdoSendAdapterPnp(AdapterDevice.DeviceExtension, StorSurpriseRemoval);
    }
    if (Irp != NULL && !AbandonReset)
    {
        ResetIrp = NULL;
        FinishRequest(Irp);
    }
    return KeReadStateEvent(Object[0]) ? STATUS_WAIT_0 : STATUS_TIMEOUT;
}

static VOID SendRequest(ULONG Index)
{
    PSCSI_REQUEST_BLOCK Srb = &RequestSrbs[Index];
    PIRP Irp = Requests[Index] = IoAllocateIrp(UnitDevice.StackSize, FALSE);
    PIO_STACK_LOCATION Stack;

    RtlZeroMemory(Srb, sizeof(*Srb));
    Srb->Length = sizeof(*Srb);
    Srb->Function = SRB_FUNCTION_EXECUTE_SCSI;
    Srb->SrbFlags = SRB_FLAGS_QUEUE_ACTION_ENABLE;
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_SCSI;
    Stack->DeviceObject = &UnitDevice;
    Stack->Parameters.Scsi.Srb = Srb;
    PortPdoScsi(&UnitDevice, Irp);
}

static VOID CheckPortRequests(SIZE_T Free, BOOLEAN VirtualDevice, PCSTR Name)
{
    PFDO_DEVICE_EXTENSION Fdo = CreateAdapter(Free, Free);
    ULONG Index, Limit, Count = 0;
    BOOLEAN BusReset, Success;

    Fdo->Miniport.PortConfig.VirtualDevice = VirtualDevice;
    if (VirtualDevice)
        Fdo->DmaAdapter = Fdo->CommonBufferAdapter = NULL;
    Fdo->Miniport.InitData = &InitData;
    Fdo->Miniport.MiniportExtension = calloc(1, sizeof(*Fdo->Miniport.MiniportExtension));
    InitData.HwResetBus = (PVOID)TestResetBus;
    Fdo->Device = &AdapterDevice;
    Fdo->PnpState = dsStarted;
    Fdo->ResetTimeOutValue = 10;
    AdapterDevice.DeviceExtension = Fdo;
    AdapterDevice.StackSize = UnitDevice.StackSize = 1;
    UnitDevice.DeviceExtension = &Unit;
    RtlZeroMemory(&Unit, sizeof(Unit));
    Unit.ExtensionType = PdoExtension;
    Unit.Device = &UnitDevice;
    Unit.FdoExtension = Fdo;
    InitializeListHead(&Fdo->PdoListHead);
    InsertTailList(&Fdo->PdoListHead, &Unit.PdoListEntry);
    InitializeListHead(&Fdo->HeldRequests);
    InitializeListHead(&Fdo->ActiveRequests);
    KeInitializeEvent(&Fdo->RequestsDrained, NotificationEvent, FALSE);
    KeInitializeEvent(&Fdo->TimeoutsStopEvent, NotificationEvent, FALSE);
    KeInitializeDpc(&Fdo->RequestRestartDpc, PortFdoRestartRequestsDpc, Fdo);
    Sent = SentResets = SentPnp = BuiltPnp = BusResets = BareRequests = 0;

    HOST_CHECK_MSG(PortFdoInitializeRequestPools(Fdo) == STATUS_SUCCESS, "%s: no pools", Name);
    if (!Fdo->RequestPoolsReady)
    {
        free(Fdo->Miniport.MiniportExtension);
        ReleaseAdapter(Fdo, Name);
        return;
    }
    Limit = Fdo->RequestLimit;
    for (Index = 0; Index <= Limit; Index++)
        SendRequest(Index);
    HOST_CHECK_MSG(Sent == Limit, "%s: %u requests sent, limit %u", Name, Sent, Limit);
    HOST_CHECK_MSG(!IsListEmpty(&Fdo->HeldRequests), "%s: the request above the limit is not held", Name);

    Fdo->ResetActive = TRUE;
    PnpDuringReset = TRUE;
    Success = PortFdoResetLogicalUnit(Fdo, &BusReset);
    HOST_CHECK_MSG(SentResets == 1, "%s: the reset did not reach the miniport", Name);
    HOST_CHECK_MSG(SentPnp == 1, "%s: the PnP request during the reset did not reach the miniport", Name);
    HOST_CHECK_MSG(Success && !BusReset, "%s: reset %u, bus reset %u", Name, Success, BusReset);

    AbandonReset = TRUE;
    Success = PortFdoResetLogicalUnit(Fdo, &BusReset);
    HOST_CHECK_MSG(SentResets == 2, "%s: the second reset did not reach the miniport", Name);
    HOST_CHECK_MSG(!Success && BusReset && BusResets == 1, "%s: reset %u, %u bus resets", Name, Success, BusResets);
    PortFdoSendAdapterPnp(Fdo, StorRemoveDevice);
    HOST_CHECK_MSG(SentPnp == 2, "%s: the PnP request after an abandoned reset did not reach the miniport", Name);
    AbandonReset = FALSE;
    if (ResetIrp != NULL)
        FinishRequest(ResetIrp);
    ResetIrp = NULL;
    Fdo->ResetActive = Fdo->BusResetActive = FALSE;

    FinishRequest(Requests[0]);
    HostRunDpc(&Fdo->RequestRestartDpc);
    HOST_CHECK_MSG(Sent == Limit + 1, "%s: the held request was not sent", Name);
    HOST_CHECK(IsListEmpty(&Fdo->HeldRequests));
    for (Index = 1; Index <= Limit; Index++)
        FinishRequest(Requests[Index]);
    for (Index = 0; Index <= Limit; Index++)
    {
        HOST_CHECK(Requests[Index]->IoStatus.Status == STATUS_SUCCESS);
        IoFreeIrp(Requests[Index]);
    }
    HOST_CHECK(BuiltPnp == RTL_NUMBER_OF(PnpIrps));
    for (Index = 0; Index < BuiltPnp; Index++)
        IoFreeIrp(PnpIrps[Index]);
    HOST_CHECK_MSG(BareRequests == 0, "%s: %u requests without an extension", Name, BareRequests);
    HOST_CHECK_MSG(Fdo->OutstandingRequests == 0, "%s: %d outstanding", Name, (int)Fdo->OutstandingRequests);
    while (InterlockedPopEntrySList(&Fdo->FreeSrbExtensions) != NULL)
        Count++;
    HOST_CHECK_MSG(Count == Limit + RESERVED, "%s: %u extensions came back, limit %u", Name, Count, Limit);

    if (VirtualDevice)
        ExFreePoolWithTag(Fdo->SrbExtensionPool, TAG_SRB_EXTENSION);
    free(Fdo->Miniport.MiniportExtension);
    ReleaseAdapter(Fdo, Name);
}

int main(void)
{
    const SIZE_T All = (SIZE_T)(REQUESTS + RESERVED) * EXTENSION_STRIDE;

    CheckStart(All, All, REQUESTS, "one run");
    CheckStart(All - 1, All, REQUESTS, "one byte short of one run");
    CheckStart(All / 7, All, REQUESTS, "a seventh");
    CheckStart(EXTENSION_STRIDE, All, REQUESTS, "one extension per run");
    CheckStart(All, All / 2, REQUESTS / 2 - RESERVED / 2, "half of the memory");
    CheckStart(EXTENSION_STRIDE, (1 + RESERVED) * EXTENSION_STRIDE, 1, "a single request");
    CheckNoMemoryThenRetry();
    CheckOnlyReserveFits();
    CheckTooLarge();
    CheckPortRequests(All, FALSE, "all of the memory");
    CheckPortRequests((1 + RESERVED) * EXTENSION_STRIDE, FALSE, "memory for one request");
    CheckPortRequests(0, TRUE, "virtual device");

    return HOST_CHECK_DONE();
}
