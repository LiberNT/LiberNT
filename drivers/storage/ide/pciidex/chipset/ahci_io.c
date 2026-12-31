/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     AHCI I/O request handling
 * COPYRIGHT:   Copyright 2026 Dmitry Borisov <di.sean@protonmail.com>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "pciidex.h"

/* 1 ms, relative to now */
#define POLLING_INTERVAL    (-10 * 1000LL)

/* SLOTS **********************************************************************/

/* The port driver calls this with its queue lock held, so its slots stay as they are */
BOOLEAN
AtaAhciAllocateSlot(
    _In_ PVOID Context,
    _In_ PATA_DEVICE_REQUEST Request,
    _In_ BOOLEAN IsStarting)
{
    PCHANNEL_DATA_AHCI ChanData = Context;
    PATA_DEVICE_REQUEST Other;
    ULONG Slot;

    /* Without FIS-based switching only one device behind a port multiplier may have commands under way */
    if (!IsStarting || (ChanData->ChanInfo & (CHANNEL_FLAG_IS_PMP | CHANNEL_FLAG_FBS_ENABLED)) != CHANNEL_FLAG_IS_PMP)
        return TRUE;

    for (Slot = 0; Slot < AHCI_MAX_COMMAND_SLOTS; Slot++)
    {
        Other = ChanData->Slots[Slot];
        if (Other && DEV_NUMBER(Other->Device) != DEV_NUMBER(Request->Device))
            return FALSE;
    }

    return TRUE;
}

/* COMMAND TABLES *************************************************************/

/* A PACKET command has no parameters of its own: the drive takes them from the CDB, which the adapter sends after it */
static
VOID
AtaAhciBuildPacketFis(
    _In_ PATA_DEVICE_REQUEST Request,
    _Inout_ PAHCI_FIS_HOST_TO_DEVICE Frame)
{
    USHORT BlockSize;

    Frame->Command = IDE_COMMAND_ATAPI_PACKET;

    if (!(Request->Flags & REQUEST_FLAG_DMA))
    {
        /* The drive hands its data out in pieces of this size */
        BlockSize = (USHORT)min(Request->DataTransferLength, ATAPI_MAX_DRQ_DATA_BLOCK);
        Frame->LbaMid = (UCHAR)BlockSize;
        Frame->LbaHigh = (UCHAR)(BlockSize >> 8);
        return;
    }

    /* Some bridges to parallel ATA must be told the direction */
    Frame->Features = IDE_FEATURE_DMA;
    if ((Request->Flags & REQUEST_FLAG_DATA_IN) && (Request->Device->TransportFlags & DEVICE_NEED_DMA_DIRECTION))
        Frame->Features |= IDE_FEATURE_DMADIR;
}

/* The FIS has zeroes where a command has no such register. A 28-bit command leaves the high order bytes out */
static
VOID
AtaAhciBuildCommandFis(
    _In_ PATA_DEVICE_REQUEST Request,
    _Inout_ PAHCI_FIS_HOST_TO_DEVICE Fis)
{
    const ATA_TASKFILE *Registers = &Request->TaskFile;
    const ULONG Flags = Request->Flags;

    /* The tag of a queued command is its slot, and in the place of the sector count */
    const UCHAR Tag = (Flags & REQUEST_FLAG_NCQ) ? (UCHAR)(Request->Slot << 3) : 0;

    if (Flags & REQUEST_FLAG_SET_AUXILIARY_FIELD)
        Fis->Auxiliary = Registers->Auxiliary;
    if (Flags & REQUEST_FLAG_SET_ICC_FIELD)
        Fis->Icc = Registers->Icc;

    /* Each register, with the byte that was written to it before */
    Fis->SectorCount = Registers->SectorCount | Tag;
    Fis->SectorCountEx = (Flags & REQUEST_FLAG_LBA48) ? Registers->SectorCountEx : 0;
    Fis->LbaLow = Registers->LowLba;
    Fis->LbaLowEx = (Flags & REQUEST_FLAG_LBA48) ? Registers->LowLbaEx : 0;
    Fis->LbaMid = Registers->MidLba;
    Fis->LbaMidEx = (Flags & REQUEST_FLAG_LBA48) ? Registers->MidLbaEx : 0;
    Fis->LbaHigh = Registers->HighLba;
    Fis->LbaHighEx = (Flags & REQUEST_FLAG_LBA48) ? Registers->HighLbaEx : 0;
    Fis->Features = Registers->Feature;
    Fis->FeaturesEx = (Flags & REQUEST_FLAG_LBA48) ? Registers->FeatureEx : 0;
    Fis->Command = Registers->Command;
}

/* What the header of a command says about its data */
static
ULONG
AtaAhciDataControl(
    _In_ const ATA_DEVICE_REQUEST *Request)
{
    const ULONG Direction = Request->Flags & (REQUEST_FLAG_DATA_IN | REQUEST_FLAG_DATA_OUT);
    ULONG Entries;

    if (!Direction)
        return 0;

    Entries = Request->SgList->NumberOfElements << AHCI_COMMAND_HEADER_PRDT_LENGTH_SHIFT;
    return (Direction & REQUEST_FLAG_DATA_OUT) ? Entries | AHCI_COMMAND_HEADER_WRITE : Entries;
}

VOID
AtaAhciPrepareIo(
    _In_ PVOID Context,
    _In_ PATA_DEVICE_REQUEST Request)
{
    PCHANNEL_DATA_AHCI ChanData = Context;
    PAHCI_COMMAND_TABLE Table = ChanData->CommandTable[Request->Slot];
    PAHCI_COMMAND_HEADER Header = &ChanData->CommandList->CommandHeader[Request->Slot];
    PAHCI_FIS_HOST_TO_DEVICE Fis = &Table->HostToDeviceFis;
    ULONG DeviceNumber = DEV_NUMBER(Request->Device);
    ULONG Control = sizeof(*Fis) / sizeof(ULONG);

    RtlZeroMemory(Fis, sizeof(*Fis));
    Fis->Type = AHCI_FIS_REGISTER_HOST_TO_DEVICE;
    Fis->Flags = (UCHAR)(UPDATE_COMMAND | DeviceNumber);
    Fis->Device = (Request->Flags & REQUEST_FLAG_SET_DEVICE_REGISTER) ? Request->TaskFile.DriveSelect : IDE_DRIVE_SELECT;
    Fis->Control = IDE_DC_ALWAYS;

    Control |= DeviceNumber << AHCI_COMMAND_HEADER_PMP_SHIFT;

    if (Request->Flags & REQUEST_FLAG_PACKET_COMMAND)
    {
        AtaAhciBuildPacketFis(Request, Fis);
        RtlCopyMemory(Table->AtapiCommand, Request->Cdb, Request->Device->CdbSize * sizeof(USHORT));
        Control |= AHCI_COMMAND_HEADER_ATAPI;
    }
    else
    {
        AtaAhciBuildCommandFis(Request, Fis);
    }

    /* The descriptor table was made before */
    Header->Control = Control | AtaAhciDataControl(Request);
    Header->PrdByteCount = 0;

    KeFlushIoBuffers(Request->Mdl, (Request->Flags & REQUEST_FLAG_DATA_IN) != 0, TRUE);
}

VOID
AtaAhciPreparePrdTable(
    _In_ PVOID Context,
    _In_ PATA_DEVICE_REQUEST Request,
    _In_ SCATTER_GATHER_LIST *__restrict SgList)
{
    PCHANNEL_DATA_AHCI ChanData = Context;
    PAHCI_PRD_TABLE_ENTRY Entry = ChanData->CommandTable[Request->Slot]->PrdTable;
    PSCATTER_GATHER_ELEMENT Element = SgList->Elements;
    ULONG i;

    ASSERT(SgList->NumberOfElements > 0 && SgList->NumberOfElements <= ChanData->MaximumPhysicalPages);

    for (i = 0; i < SgList->NumberOfElements; i++)
    {
        ASSERT(Element[i].Length > 0 && Element[i].Length < AHCI_MAX_PRD_LENGTH);
        ASSERT(!(Element[i].Length & ATA_MIN_BUFFER_ALIGNMENT));
        ASSERT(!Element[i].Address.HighPart || (ChanData->Controller->AhciCapabilities & AHCI_CAP_S64A));

        Entry[i].DataBaseLow = Element[i].Address.LowPart;
        Entry[i].DataBaseHigh = Element[i].Address.HighPart;
        Entry[i].ByteCount = Element[i].Length - 1;
    }

    Entry[SgList->NumberOfElements - 1].ByteCount |= AHCI_PRD_INTERRUPT_ON_COMPLETION;
}

/* START **********************************************************************/

/* The port is polled while commands run, for an interrupt that does not arrive */
static
VOID
AtaAhciQueuePollingTimer(
    _In_ PCHANNEL_DATA_AHCI ChanData)
{
    const LARGE_INTEGER Interval = { .QuadPart = POLLING_INTERVAL };

    /* A timer cannot be set with the interrupt lock held. The DPC comes back here if there is still something to do */
    if (KeGetCurrentIrql() <= DISPATCH_LEVEL)
        KeSetTimer(&ChanData->PollingTimer, Interval, &ChanData->PollingTimerDpc);
    else
        KeInsertQueueDpc(&ChanData->PollingTimerDpc, NULL, NULL);
}

/* Called with the interrupt lock held */
BOOLEAN
AtaAhciStartIo(
    _In_ PVOID Context,
    _In_ PATA_DEVICE_REQUEST Request)
{
    PCHANNEL_DATA_AHCI ChanData = Context;
    UCHAR DeviceNumber = (UCHAR)DEV_NUMBER(Request->Device);
    ULONG SlotBit = 1UL << Request->Slot;

    ChanData->ActiveSlotsBitmap |= SlotBit;

    if (Request->Flags & REQUEST_FLAG_NCQ)
    {
        ChanData->ActiveQueuedSlotsBitmap |= SlotBit;
        AHCI_PORT_WRITE(ChanData->IoBase, PxSataActive, SlotBit);
    }

    if ((ChanData->ChanInfo & CHANNEL_FLAG_FBS_ENABLED) && ChanData->LastFbsDeviceNumber != DeviceNumber)
    {
        ChanData->LastFbsDeviceNumber = DeviceNumber;
        AHCI_PORT_WRITE(ChanData->IoBase,
                        PxFisSwitchingControl,
                        AHCI_FBS_ENABLE | (DeviceNumber << AHCI_FBS_ISSUE_SHIFT));
    }

    /* The adapter reads the command table as soon as it sees the command */
    KeMemoryBarrier();
    AHCI_PORT_WRITE(ChanData->IoBase, PxCommandIssue, SlotBit);

    AtaAhciQueuePollingTimer(ChanData);
    return FALSE;
}

/* COMPLETION *****************************************************************/

static
VOID
AtaAhciFinishCommand(
    _In_ PCHANNEL_DATA_AHCI ChanData,
    _In_ ULONG Slot)
{
    PATA_DEVICE_REQUEST Done = ChanData->Slots[Slot];
    ULONG Transferred = ChanData->CommandList->CommandHeader[Slot].PrdByteCount;

    ASSERT(Done && Done->Slot == Slot);

    Done->SrbStatus = SRB_STATUS_SUCCESS;

    /* The byte count is not valid for queued commands */
    if ((Done->Flags & (REQUEST_FLAG_DATA_IN | REQUEST_FLAG_DATA_OUT)) &&
        !(Done->Flags & REQUEST_FLAG_NCQ) &&
        Transferred < Done->DataTransferLength)
    {
        Done->DataTransferLength = Transferred;
        Done->SrbStatus = SRB_STATUS_DATA_OVERRUN;
    }

    if (Done->Flags & REQUEST_FLAG_SAVE_TASK_FILE)
        AtaAhciSaveTaskFile(ChanData, Done, FALSE);
}

static
VOID
AtaAhciFinishCommands(
    _In_ PCHANNEL_DATA_AHCI ChanData)
{
    ULONG Running, Finished, Slots, Slot;

    /* A device clears the active bit of a queued command, the adapter the issue bit of any other one */
    Running = AHCI_PORT_READ(ChanData->IoBase, ChanData->ActiveQueuedSlotsBitmap ? PxSataActive : PxCommandIssue);

    Finished = ChanData->ActiveSlotsBitmap & ~Running;
    if (!Finished)
        return;

    ChanData->ActiveSlotsBitmap &= ~Finished;
    ChanData->ActiveQueuedSlotsBitmap &= ~Finished;

    for (Slots = Finished; Slots != 0; Slots &= Slots - 1)
    {
        _BitScanForward(&Slot, Slots);
        AtaAhciFinishCommand(ChanData, Slot);
    }

    ChanData->PortNotification(AtaRequestComplete, ChanData->PortContext, Finished);
}

static
VOID
AtaAhciForwardNotification(
    _In_ PCHANNEL_DATA_AHCI ChanData)
{
    ULONG Devices = AHCI_PORT_READ(ChanData->IoBase, PxSataNotification);

    if (!Devices)
        return;

    AHCI_PORT_WRITE(ChanData->IoBase, PxSataNotification, Devices);

    /* TODO: tell the port which devices behind a port multiplier have sent the notification */
    ChanData->PortNotification(AtaAsyncNotificationDetected, ChanData->PortContext, 1UL);
}

/* Called with the interrupt lock held */
static
VOID
AtaAhciServicePort(
    _In_ PCHANNEL_DATA_AHCI ChanData)
{
    ULONG Status = AHCI_PORT_READ(ChanData->IoBase, PxInterruptStatus);

    /* Clear what is handled now, before the state is read that it reports */
    AHCI_PORT_WRITE(ChanData->IoBase, PxInterruptStatus, Status);
    AHCI_PORT_WRITE(ChanData->IoBase, PxSataError, AHCI_PORT_READ(ChanData->IoBase, PxSataError));

    AtaAhciFinishCommands(ChanData);

    if (Status & AHCI_PXIRQ_SDBS)
        AtaAhciForwardNotification(ChanData);

    if (Status & AHCI_PXIRQ_PORT_STATUS)
        AtaAhciHandlePortStateChange(ChanData, Status);

    if (Status & AHCI_PXIRQ_FATAL_ERROR)
        AtaAhciHandleFatalError(ChanData);
}

BOOLEAN
NTAPI
AtaAhciHbaIsr(
    _In_ PKINTERRUPT Interrupt,
    _In_ PVOID Context)
{
    PATA_CONTROLLER Adapter = Context;
    ULONG Status, Ports, Port;

    UNREFERENCED_PARAMETER(Interrupt);

    Status = AHCI_HBA_READ(Adapter->IoBase, HbaInterruptStatus);
    if (!Status)
        return FALSE;

    for (Ports = Status & Adapter->ChannelBitmap; Ports != 0; Ports &= Ports - 1)
    {
        _BitScanForward(&Port, Ports);
        AtaAhciServicePort(Adapter->Channels[Port]);
    }

    AHCI_HBA_WRITE(Adapter->IoBase, HbaInterruptStatus, Status);
    return TRUE;
}

VOID
NTAPI
AtaAhciPollingTimerDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID Context,
    _In_opt_ PVOID Unused1,
    _In_opt_ PVOID Unused2)
{
    PCHANNEL_DATA_AHCI ChanData = Context;
    PATA_CONTROLLER Controller = ChanData->Controller;
    ULONG PortBit = 1UL << ChanData->Channel;
    BOOLEAN IsNeeded;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(Unused1);
    UNREFERENCED_PARAMETER(Unused2);

    OldIrql = KeAcquireInterruptSpinLock(Controller->InterruptObject);

    if (ChanData->ActiveSlotsBitmap &&
        (AHCI_PORT_READ(ChanData->IoBase, PxInterruptStatus) ||
         (AHCI_HBA_READ(Controller->IoBase, HbaInterruptStatus) & PortBit)))
    {
        AtaAhciServicePort(ChanData);
        AHCI_HBA_WRITE(Controller->IoBase, HbaInterruptStatus, PortBit);
    }

    IsNeeded = ChanData->ActiveSlotsBitmap && !ChanData->IsPollingStopped;

    KeReleaseInterruptSpinLock(Controller->InterruptObject, OldIrql);

    if (IsNeeded)
        AtaAhciQueuePollingTimer(ChanData);
}

DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaAhciStopPollingTimer(
    _In_ PCHANNEL_DATA_AHCI ChanData)
{
    PKINTERRUPT InterruptObject = ChanData->Controller->InterruptObject;
    KIRQL OldIrql;

    OldIrql = KeAcquireInterruptSpinLock(InterruptObject);
    ChanData->IsPollingStopped = TRUE;
    KeReleaseInterruptSpinLock(InterruptObject, OldIrql);
}
