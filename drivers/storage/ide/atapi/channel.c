/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start, stop and end of a channel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "channel.h"
#include <ntifs.h>

/* What the controller driver says about the channel */
#define PORT_FLAGS_FROM_CONTROLLER \
    (PORT_FLAG_IS_SIMPLEX | PORT_FLAG_PIO_VIA_DMA | PORT_FLAG_IS_EXTERNAL | PORT_FLAG_NCQ | PORT_FLAG_IS_AHCI | \
     PORT_FLAG_PIO_ONLY | PORT_FLAG_PIO_FOR_LBA48_XFER)

/* START **********************************************************************/

static
CODE_SEG("PAGE")
ULONG
AtaChanGetPortFlags(
    _In_ const PCIIDEX_CHANNEL_INTERFACE* Interface)
{
    ULONG PortFlags = 0;

    PAGED_CODE();

    if (Interface->HwSyncObject)
        PortFlags |= PORT_FLAG_IS_SIMPLEX;
    if (!(Interface->TransferModeSupported & ~PIO_ALL))
        PortFlags |= PORT_FLAG_PIO_ONLY;
    if (Interface->Flags & ATA_CHANNEL_FLAG_PIO_VIA_DMA)
        PortFlags |= PORT_FLAG_PIO_VIA_DMA;
    if (Interface->Flags & ATA_CHANNEL_FLAG_IS_EXTERNAL)
        PortFlags |= PORT_FLAG_IS_EXTERNAL;
    if (Interface->Flags & ATA_CHANNEL_FLAG_NCQ)
        PortFlags |= PORT_FLAG_NCQ;
    if (Interface->Flags & ATA_CHANNEL_FLAG_IS_AHCI)
        PortFlags |= PORT_FLAG_IS_AHCI;
    if (Interface->Flags & ATA_CHANNEL_FLAG_PIO_FOR_LBA48_XFER)
        PortFlags |= PORT_FLAG_PIO_FOR_LBA48_XFER;

    return PortFlags;
}

static
CODE_SEG("PAGE")
VOID
AtaChanTakeInterface(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ const PCIIDEX_CHANNEL_INTERFACE* Interface)
{
    PAGED_CODE();

    PortData->PortFlags &= ~PORT_FLAGS_FROM_CONTROLLER;
    PortData->PortFlags |= AtaChanGetPortFlags(Interface);

    /* Objects */
    PortData->ChannelContext = Interface->ChannelContext;
    PortData->ChannelObject = Interface->ChannelObject;
    PortData->InterruptObject = Interface->InterruptObject;
    PortData->DmaAdapter = Interface->DmaAdapter;
    PortData->HwSyncObject = Interface->HwSyncObject;

    /* Limits */
    PortData->PortNumber = Interface->Channel;
    PortData->MaxTargetId = Interface->MaxTargetId;
    PortData->QueueDepth = Interface->QueueDepth;
    PortData->MaximumTransferLength = Interface->MaximumTransferLength;
    PortData->MaximumPhysicalPages = Interface->MaximumPhysicalPages;

    /* The channel as a whole */
    PortData->AttachChannel = Interface->AttachChannel;
    PortData->AbortChannel = Interface->AbortChannel;
    PortData->ResetChannel = Interface->ResetChannel;
    PortData->EnumerateChannel = Interface->EnumerateChannel;
    PortData->DowngradeInterfaceSpeed = Interface->DowngradeInterfaceSpeed;

    /* Its devices */
    PortData->IdentifyDevice = Interface->IdentifyDevice;
    PortData->SetDeviceData = Interface->SetDeviceData;
    PortData->GetInitTaskFile = Interface->GetInitTaskFile;
    PortData->SetTransferMode = Interface->SetTransferMode;

    /* Requests */
    PortData->AllocateSlot = Interface->AllocateSlot;
    PortData->PreparePrdTable = Interface->PreparePrdTable;
    PortData->PrepareIo = Interface->PrepareIo;
    PortData->StartIo = Interface->StartIo;
    PortData->DumpPrepare = Interface->DumpPrepare;
    PortData->DumpWrite = Interface->DumpWrite;
    PortData->DumpFlush = Interface->DumpFlush;

    *Interface->PortContext = PortData;
    *Interface->PortNotification = AtaPortNotification;
    *Interface->Slots = PortData->Slots;
}

/* For the commands of the port itself. An IDE controller takes 32-bit addresses and stays inside of 64 KB */
static
CODE_SEG("PAGE")
NTSTATUS
AtaChanAllocateMemory(
    _In_ PATAPORT_PORT_DATA PortData)
{
    PSCATTER_GATHER_LIST SgList = (PSCATTER_GATHER_LIST)PortData->LocalSgListBuffer;
    PHYSICAL_ADDRESS Lowest, Highest, Boundary;

    PAGED_CODE();

    /* Lets a transfer go on when there is no address space left for its data. The port works without it */
    if (!(PortData->PortFlags & PORT_FLAG_PIO_VIA_DMA) && !PortData->ReservedVaSpace)
        PortData->ReservedVaSpace = MmAllocateMappingAddress(ATA_RESERVED_PAGES * PAGE_SIZE, ATAPORT_TAG);

    if (PortData->LocalBuffer)
        return STATUS_SUCCESS;

    Lowest.QuadPart = 0;
    Highest.QuadPart = MAXULONG;
    Boundary.QuadPart = 0x10000;
    PortData->LocalBuffer = MmAllocateContiguousMemorySpecifyCache(ATA_LOCAL_BUFFER_SIZE,
                                                                   Lowest,
                                                                   Highest,
                                                                   Boundary,
                                                                   MmNonCached);
    if (!PortData->LocalBuffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    SgList->NumberOfElements = 1;
    SgList->Elements[0].Address = MmGetPhysicalAddress(PortData->LocalBuffer);
    SgList->Elements[0].Length = ATA_LOCAL_BUFFER_SIZE;

    return STATUS_SUCCESS;
}

static
CODE_SEG("PAGE")
VOID
AtaChanInitializePort(
    _In_ PATAPORT_PORT_DATA PortData)
{
    PATA_WORKER_CONTEXT Worker = &PortData->Worker;

    PAGED_CODE();

    /* All slots are free, and the search for one starts behind the last one */
    PortData->MaxSlotsBitmap = NUM_TO_BITMAP(PortData->QueueDepth);
    PortData->FreeSlotsBitmap = PortData->MaxSlotsBitmap;
    PortData->LastUsedSlot = RTL_BITS_OF(ULONG) - 1;
    PortData->InterruptFlags = PORT_INT_FLAG_IS_IO_ACTIVE;
    InitializeListHead(&PortData->PortQueueList);
    KeInitializeEvent(&PortData->QueueStoppedEvent, NotificationEvent, FALSE);

    KeInitializeSpinLock(&Worker->Lock);
    KeInitializeEvent(&Worker->ThreadEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Worker->EnumerationEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Worker->CompletionEvent, NotificationEvent, FALSE);
    KeInitializeDpc(&Worker->Dpc, AtaPortWorkerSignalDpc, PortData);
    KeInitializeDpc(&Worker->NotificationDpc, AtaStorageNotificationlDpc, PortData);
    Worker->InternalRequest.Complete = AtaPortCompleteInternalRequest;
#if DBG
    Worker->InternalRequest.Signature = ATA_DEVICE_REQUEST_SIGNATURE;
#endif
}

static
CODE_SEG("PAGE")
VOID
AtaChanTellThreadToEnd(
    _In_ PATAPORT_PORT_DATA PortData)
{
    PAGED_CODE();

    PortData->PortFlags |= PORT_FLAG_EXIT_THREAD;
    AtaPortSignalWorkerThread(PortData);
}

static
CODE_SEG("PAGE")
NTSTATUS
AtaChanCreateThread(
    _In_ PATAPORT_PORT_DATA PortData)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE ThreadHandle;
    PVOID Thread;
    NTSTATUS Status;

    PAGED_CODE();

    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = PsCreateSystemThread(&ThreadHandle,
                                  THREAD_ALL_ACCESS,
                                  &ObjectAttributes,
                                  NULL,
                                  NULL,
                                  AtaPortWorkerThread,
                                  PortData);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObReferenceObjectByHandle(ThreadHandle, SYNCHRONIZE, *PsThreadType, KernelMode, &Thread, NULL);
    if (NT_SUCCESS(Status))
    {
        PortData->Worker.Thread = Thread;
    }
    else
    {
        /* Nobody could wait for the thread later on, and it uses the device extension */
        AtaChanTellThreadToEnd(PortData);
        ZwWaitForSingleObject(ThreadHandle, FALSE, NULL);
    }

    ZwClose(ThreadHandle);

    return Status;
}

static
CODE_SEG("PAGE")
NTSTATUS
AtaChanStartTimer(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt)
{
    PATAPORT_PORT_DATA PortData = &ChanExt->PortData;
    NTSTATUS Status;

    PAGED_CODE();

    if (PortData->PortFlags & PORT_FLAG_IO_TIMER_ACTIVE)
        return STATUS_SUCCESS;

    Status = IoInitializeTimer(ChanExt->Common.Self, AtaPortIoTimer, PortData);
    if (!NT_SUCCESS(Status))
        return Status;

    IoStartTimer(ChanExt->Common.Self);
    PortData->PortFlags |= PORT_FLAG_IO_TIMER_ACTIVE;

    return STATUS_SUCCESS;
}

/* What the first start makes. The thread, the names and the timer outlive a stop */
static
CODE_SEG("PAGE")
NTSTATUS
AtaChanPrepare(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt)
{
    PATAPORT_PORT_DATA PortData = &ChanExt->PortData;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (!PortData->Worker.Thread)
    {
        Status = AtaChanAllocateMemory(PortData);
        if (NT_SUCCESS(Status))
        {
            AtaChanInitializePort(PortData);
            Status = AtaChanCreateThread(PortData);
        }
    }

    if (NT_SUCCESS(Status))
        Status = AtaChanCreateLinks(ChanExt);
    if (NT_SUCCESS(Status))
        Status = AtaChanStartTimer(ChanExt);

    return Status;
}

/*
 * After a failure the PnP manager removes the device, and what is there by then goes with it.
 * A channel that works is started again when the resources of a device in its stack have changed.
 */
CODE_SEG("PAGE")
NTSTATUS
AtaFdoStartDevice(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt,
    _In_ PCM_RESOURCE_LIST ResourcesTranslated)
{
    PATAPORT_PORT_DATA PortData = &ChanExt->PortData;
    PCIIDEX_CHANNEL_INTERFACE Interface = { 0 };
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(ResourcesTranslated);

    if (PortData->PortFlags & PORT_FLAG_CHANNEL_ATTACHED)
        return STATUS_SUCCESS;

    INFO("Starting channel %lu\n", ChanExt->DeviceObjectNumber);

    Status = AtaPnpQueryInterface(&ChanExt->Common,
                                  &GUID_PCIIDE_INTERFACE_ROS,
                                  &Interface,
                                  PCIIDEX_INTERFACE_VERSION,
                                  sizeof(Interface));
    if (NT_SUCCESS(Status))
    {
        AtaChanTakeInterface(PortData, &Interface);
        AtaSetPortRegistryKey(ChanExt, DD_ATA_REG_MAX_TARGET_ID, PortData->MaxTargetId);

        Status = AtaChanPrepare(ChanExt);
    }

    if (NT_SUCCESS(Status))
        Status = PortData->AttachChannel(PortData->ChannelContext, TRUE);

    if (!NT_SUCCESS(Status))
    {
        ERR("Channel %lu does not start, status 0x%lx\n", ChanExt->DeviceObjectNumber, Status);
        return Status;
    }

    PortData->PortFlags |= PORT_FLAG_CHANNEL_ATTACHED;
    AtaChanEnableInterface(ChanExt);

    return STATUS_SUCCESS;
}

/* END ************************************************************************/

static
CODE_SEG("PAGE")
VOID
AtaChanWaitForThread(
    _In_ PATAPORT_PORT_DATA PortData)
{
    LARGE_INTEGER Interval;

    PAGED_CODE();

    Interval.QuadPart = -10 * 1000 * 10;
    while (!(PortData->InterruptFlags & PORT_INT_FLAG_IS_IO_ACTIVE))
        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
}

/* The devices are stopped before their port, so only the port thread can still use the channel */
CODE_SEG("PAGE")
VOID
AtaChanStop(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt)
{
    PATAPORT_PORT_DATA PortData = &ChanExt->PortData;

    PAGED_CODE();

    if (!(PortData->PortFlags & PORT_FLAG_CHANNEL_ATTACHED))
        return;

    AtaChanDisableInterface(ChanExt);

    /* The last interrupt before the channel is quiet may bring new work, and that work turns the interrupts on again */
    do
    {
        AtaChanWaitForThread(PortData);
        PortData->AttachChannel(PortData->ChannelContext, FALSE);
    } while (!(PortData->InterruptFlags & PORT_INT_FLAG_IS_IO_ACTIVE));

    /* FIXME: The port thread still takes the lock of the interrupt object, which an IDE channel frees with its stop */
    PortData->PortFlags &= ~PORT_FLAG_CHANNEL_ATTACHED;
}

/* The hardware is gone, or the device is removed. Its device object can still be open */
CODE_SEG("PAGE")
VOID
AtaChanClose(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt)
{
    PATAPORT_PORT_DATA PortData = &ChanExt->PortData;

    PAGED_CODE();

    AtaChanDeleteInterface(ChanExt);
    AtaChanDeleteLinks(ChanExt);

    /* The thread ends the commands and gives the channel back before it ends */
    if (PortData->Worker.Thread)
    {
        AtaChanTellThreadToEnd(PortData);
        KeWaitForSingleObject(PortData->Worker.Thread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(PortData->Worker.Thread);
        PortData->Worker.Thread = NULL;
    }

    if (PortData->PortFlags & PORT_FLAG_IO_TIMER_ACTIVE)
        IoStopTimer(ChanExt->Common.Self);

    PortData->PortFlags &= ~(PORT_FLAG_IO_TIMER_ACTIVE | PORT_FLAG_CHANNEL_ATTACHED);
}

/* The last request of the channel, after it was closed. Nobody else uses the device extension any more */
CODE_SEG("PAGE")
VOID
AtaChanFree(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt)
{
    PATAPORT_PORT_DATA PortData = &ChanExt->PortData;
    PATAPORT_DEVICE_EXTENSION DevExt;

    PAGED_CODE();

    while ((DevExt = AtaChanTakeDevice(ChanExt)) != NULL)
    {
        /* The PnP manager removes a device that was reported missing before it removes the port */
        ASSERT(!DevExt->ReportedMissing);

        /* From here on the device takes no request, even if its object lives on */
        if (NT_SUCCESS(IoAcquireRemoveLock(&DevExt->Common.RemoveLock, DevExt)))
            IoReleaseRemoveLockAndWait(&DevExt->Common.RemoveLock, DevExt);

        AtaReqFlushDeviceQueue(&DevExt->Device);
        AtaPdoFreeDevice(DevExt);
    }

    if (PortData->LocalBuffer)
        MmFreeContiguousMemorySpecifyCache(PortData->LocalBuffer, ATA_LOCAL_BUFFER_SIZE, MmNonCached);
    if (PortData->ReservedVaSpace)
        MmFreeMappingAddress(PortData->ReservedVaSpace, ATAPORT_TAG);

    PortData->LocalBuffer = NULL;
    PortData->ReservedVaSpace = NULL;
}
