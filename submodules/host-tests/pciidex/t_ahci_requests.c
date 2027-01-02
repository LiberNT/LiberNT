/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An AHCI port builds, issues and completes commands, one device at a time behind a simple port multiplier
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/pciidex/pciidex.h"
#include <hostrt.h>
#include <stdarg.h>

#define ELEMENTS 3

static ATA_CONTROLLER Controller;
static CHANNEL_DATA_AHCI Channel;
static UCHAR Interrupt[64];
static ULONG Hba[0x400], PortRegisters[0x20];
static union { AHCI_COMMAND_TABLE Table; UCHAR Bytes[sizeof(AHCI_COMMAND_TABLE) + ELEMENTS * sizeof(AHCI_PRD_TABLE_ENTRY)]; } Tables[AHCI_MAX_COMMAND_SLOTS];
static AHCI_COMMAND_HEADER Headers[AHCI_MAX_COMMAND_SLOTS];
static PATA_DEVICE_REQUEST Slots[AHCI_MAX_COMMAND_SLOTS];
static ATA_DEVICE_REQUEST Requests[AHCI_MAX_COMMAND_SLOTS];
static ATA_IO_CONTEXT_COMMON Devices[4];

#define PORT_REGISTER(Register) PortRegisters[(Register) / sizeof(ULONG)]
#define HBA_REGISTER(Register) Hba[(Register) / sizeof(ULONG)]

static ULONG Completed, Notified, Saved, FatalErrors, StateChanges;

VOID AtaAhciSaveTaskFile(PCHANNEL_DATA_AHCI ChanData, PATA_DEVICE_REQUEST Request, BOOLEAN ProcessErrorStatus)
{
    HOST_CHECK(ChanData == &Channel && !ProcessErrorStatus);
    Saved |= 1UL << Request->Slot;
}
VOID AtaAhciHandleFatalError(PCHANNEL_DATA_AHCI ChanData) { FatalErrors++; }
VOID AtaAhciHandlePortStateChange(PCHANNEL_DATA_AHCI ChanData, ULONG InterruptStatus) { HOST_CHECK(InterruptStatus & AHCI_PXIRQ_PORT_STATUS); StateChanges++; }

static VOID __cdecl Notification(PORT_NOTIFICATION_TYPE Type, PVOID PortContext, ...)
{
    va_list Arguments;

    HOST_CHECK(PortContext == &Channel);
    va_start(Arguments, PortContext);
    if (Type == AtaRequestComplete)
        Completed |= va_arg(Arguments, ULONG);
    else if (Type == AtaAsyncNotificationDetected)
        Notified |= va_arg(Arguments, ULONG);
    else
        HOST_CHECK(FALSE);
    va_end(Arguments);
}

static VOID Reset(ULONG ChanInfo)
{
    ULONG i;

    memset(&Channel, 0, sizeof(Channel));
    memset(PortRegisters, 0, sizeof(PortRegisters));
    memset(Hba, 0, sizeof(Hba));
    memset(Slots, 0, sizeof(Slots));
    memset(Requests, 0, sizeof(Requests));
    memset(Tables, 0xCC, sizeof(Tables));
    memset(Headers, 0xCC, sizeof(Headers));
    Completed = Notified = Saved = FatalErrors = StateChanges = 0;
    Controller.Flags = CTRL_FLAG_IS_AHCI;
    Controller.InterruptObject = (PKINTERRUPT)Interrupt;
    Controller.IoBase = (PVOID)Hba;
    Controller.AhciCapabilities = AHCI_CAP_S64A;
    Controller.Channels[2] = &Channel;
    Controller.ChannelBitmap = 1 << 2;
    Channel.Controller = &Controller;
    Channel.Channel = 2;
    Channel.IoBase = PortRegisters;
    Channel.ChanInfo = ChanInfo;
    Channel.MaximumPhysicalPages = ELEMENTS;
    Channel.CommandList = (PAHCI_COMMAND_LIST)Headers;
    Channel.Slots = Slots;
    Channel.PortContext = &Channel;
    Channel.PortNotification = Notification;
    KeInitializeTimer(&Channel.PollingTimer);
    KeInitializeDpc(&Channel.PollingTimerDpc, AtaAhciPollingTimerDpc, &Channel);
    for (i = 0; i < AHCI_MAX_COMMAND_SLOTS; i++)
        Channel.CommandTable[i] = &Tables[i].Table;
    for (i = 0; i < 4; i++)
        Devices[i] = (ATA_IO_CONTEXT_COMMON){ .TransportFlags = i, .CdbSize = 12 / sizeof(USHORT) };
}

static PATA_DEVICE_REQUEST NewRequest(ULONG Slot, ULONG Device, ULONG Flags)
{
    PATA_DEVICE_REQUEST Request = &Requests[Slot];

    memset(Request, 0, sizeof(*Request));
    Request->Slot = Slot;
    Request->Device = &Devices[Device];
    Request->Flags = Flags;
    return Request;
}

/* The port driver holds its queue lock, and lists a request after it got its slot until it is about to give it back */
static BOOLEAN Claim(ULONG Slot, ULONG Device, ULONG Flags)
{
    PATA_DEVICE_REQUEST Request = NewRequest(Slot, Device, Flags);

    if (!AtaAhciAllocateSlot(&Channel, Request, TRUE))
        return FALSE;
    Slots[Slot] = Request;
    return TRUE;
}
static VOID Release(ULONG Slot)
{
    Slots[Slot] = NULL;
    HOST_CHECK(AtaAhciAllocateSlot(&Channel, &Requests[Slot], FALSE));
}

static VOID TestOneDeviceAtATime(VOID)
{
    Reset(CHANNEL_FLAG_IS_PMP);
    HOST_CHECK_MSG(Claim(0, 1, REQUEST_FLAG_NCQ), "a device behind a port multiplier without a device 0 gets no slot");
    if (!Slots[0])
    {
        Claim(0, 0, 0);
        Release(0);
        HOST_CHECK(Claim(0, 1, REQUEST_FLAG_NCQ));
    }
    HOST_CHECK(Claim(1, 1, REQUEST_FLAG_NCQ) && Claim(5, 1, REQUEST_FLAG_NCQ));
    HOST_CHECK(!Claim(2, 2, REQUEST_FLAG_NCQ) && !Claim(2, 0, 0));
    Release(0);
    HOST_CHECK_MSG(!Claim(2, 2, REQUEST_FLAG_NCQ), "a second device gets a slot while two commands of the first one run");
    if (Slots[2])
        Release(2);
    Release(5);
    HOST_CHECK_MSG(!Claim(2, 2, REQUEST_FLAG_NCQ), "a second device gets a slot while a command of the first one runs");
    if (Slots[2])
        Release(2);
    HOST_CHECK(Claim(3, 1, REQUEST_FLAG_NCQ));
    Release(1);
    Release(3);
    HOST_CHECK(Claim(2, 2, REQUEST_FLAG_NCQ) && !Claim(0, 1, 0));
    Release(2);
    HOST_CHECK(Claim(0, 0, 0));
}

static VOID TestSeveralDevices(VOID)
{
    Reset(CHANNEL_FLAG_IS_PMP | CHANNEL_FLAG_HAS_FBS | CHANNEL_FLAG_FBS_ENABLED);
    HOST_CHECK(Claim(0, 1, REQUEST_FLAG_NCQ) && Claim(1, 2, REQUEST_FLAG_NCQ) && Claim(2, 0, REQUEST_FLAG_NCQ));
    Release(1);
    Release(0);
    Release(2);
    Reset(0);
    HOST_CHECK(Claim(0, 0, REQUEST_FLAG_NCQ) && Claim(1, 0, REQUEST_FLAG_NCQ));
    Release(0);
    Release(1);
}

static VOID SetTaskFile(PATA_TASKFILE TaskFile)
{
    PUCHAR Bytes = (PUCHAR)TaskFile;
    ULONG i;

    for (i = 0; i < sizeof(*TaskFile); i++)
        Bytes[i] = (UCHAR)(0x10 + i);
    TaskFile->SectorCount = 0x05;
}

static VOID TestTaskFile(VOID)
{
    static const ULONG Flags[] = { 0, REQUEST_FLAG_LBA48, REQUEST_FLAG_LBA48 | REQUEST_FLAG_NCQ, REQUEST_FLAG_SET_DEVICE_REGISTER,
        REQUEST_FLAG_SET_ICC_FIELD | REQUEST_FLAG_SET_AUXILIARY_FIELD };
    AHCI_FIS_HOST_TO_DEVICE Expected, *Fis = &Tables[9].Table.HostToDeviceFis;
    PATA_DEVICE_REQUEST Request;
    PATA_TASKFILE File;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Flags); i++)
    {
        Reset(0);
        Request = NewRequest(9, 3, Flags[i]);
        File = &Request->TaskFile;
        SetTaskFile(File);
        AtaAhciPrepareIo(&Channel, Request);
        memset(&Expected, 0, sizeof(Expected));
        Expected.Type = 0x27;
        Expected.Flags = 0x83;
        Expected.Control = 0x08;
        Expected.Device = Flags[i] & REQUEST_FLAG_SET_DEVICE_REGISTER ? File->DriveSelect : 0xA0;
        Expected.Command = File->Command;
        Expected.Features = File->Feature;
        Expected.LbaLow = File->LowLba;
        Expected.LbaMid = File->MidLba;
        Expected.LbaHigh = File->HighLba;
        Expected.SectorCount = Flags[i] & REQUEST_FLAG_NCQ ? 0x05 | 9 << 3 : 0x05;
        if (Flags[i] & REQUEST_FLAG_LBA48)
        {
            Expected.LbaLowEx = File->LowLbaEx;
            Expected.LbaMidEx = File->MidLbaEx;
            Expected.LbaHighEx = File->HighLbaEx;
            Expected.FeaturesEx = File->FeatureEx;
            Expected.SectorCountEx = File->SectorCountEx;
        }
        if (Flags[i] & REQUEST_FLAG_SET_ICC_FIELD)
        {
            Expected.Icc = File->Icc;
            Expected.Auxiliary = File->Auxiliary;
        }
        HOST_CHECK_MSG(!memcmp(Fis, &Expected, sizeof(Expected)), "the frame for the flags %#x is wrong", Flags[i]);
        HOST_CHECK(Headers[9].Control == (5 | 3 << 12) && Headers[9].PrdByteCount == 0 && Headers[9].CommandTableBaseLow == 0xCCCCCCCC);
        HOST_CHECK(Tables[9].Bytes[64] == 0xCC && Headers[8].Control == 0xCCCCCCCC && Headers[10].Control == 0xCCCCCCCC);
    }
}

static SCATTER_GATHER_LIST *NewList(VOID)
{
    static UCHAR Buffer[FIELD_OFFSET(SCATTER_GATHER_LIST, Elements) + ELEMENTS * sizeof(SCATTER_GATHER_ELEMENT)] __attribute__((aligned(16)));
    PSCATTER_GATHER_LIST List = (PSCATTER_GATHER_LIST)Buffer;
    ULONG i;

    List->NumberOfElements = ELEMENTS;
    for (i = 0; i < ELEMENTS; i++)
    {
        List->Elements[i].Address.QuadPart = 0x100001000ULL * (i + 1);
        List->Elements[i].Length = 0x200 * (i + 1);
    }
    return List;
}

static VOID TestPacket(VOID)
{
    PATA_DEVICE_REQUEST Request;
    PAHCI_FIS_HOST_TO_DEVICE Fis = &Tables[0].Table.HostToDeviceFis;
    ULONG i, Size;

    for (Size = 12; Size <= 16; Size += 4)
    {
        Reset(0);
        Devices[1].CdbSize = (UCHAR)(Size / sizeof(USHORT));
        Devices[1].TransportFlags |= DEVICE_IS_ATAPI;
        Request = NewRequest(0, 1, REQUEST_FLAG_PACKET_COMMAND | REQUEST_FLAG_DATA_IN | REQUEST_FLAG_HAS_SG_LIST);
        for (i = 0; i < 16; i++)
            Request->Cdb[i] = (UCHAR)(i + 1);
        Request->DataTransferLength = 0x1234;
        Request->SgList = NewList();
        AtaAhciPrepareIo(&Channel, Request);
        HOST_CHECK(Fis->Command == 0xA0 && Fis->Features == 0 && Fis->LbaMid == 0x34 && Fis->LbaHigh == 0x12 && Fis->LbaLow == 0);
        HOST_CHECK_MSG(!memcmp(Tables[0].Table.AtapiCommand, Request->Cdb, Size), "a packet of %u bytes is not copied whole", Size);
        HOST_CHECK(Size == 16 || Tables[0].Table.AtapiCommand[12] == 0xCC);
        HOST_CHECK(Headers[0].Control == (5 | AHCI_COMMAND_HEADER_ATAPI | 1 << 12 | ELEMENTS << 16));
        Request->DataTransferLength = 0x100000;
        AtaAhciPrepareIo(&Channel, Request);
        HOST_CHECK(Fis->LbaMid == (ATAPI_MAX_DRQ_DATA_BLOCK & 0xFF) && Fis->LbaHigh == ATAPI_MAX_DRQ_DATA_BLOCK >> 8);
    }
    Request->Flags |= REQUEST_FLAG_DMA;
    AtaAhciPrepareIo(&Channel, Request);
    HOST_CHECK(Fis->Features == IDE_FEATURE_DMA && !Fis->LbaMid && !Fis->LbaHigh);
    Devices[1].TransportFlags |= DEVICE_NEED_DMA_DIRECTION;
    AtaAhciPrepareIo(&Channel, Request);
    HOST_CHECK(Fis->Features == (IDE_FEATURE_DMA | IDE_FEATURE_DMADIR));
    Request->Flags ^= REQUEST_FLAG_DATA_IN | REQUEST_FLAG_DATA_OUT;
    AtaAhciPrepareIo(&Channel, Request);
    HOST_CHECK(Fis->Features == IDE_FEATURE_DMA);
    HOST_CHECK(Headers[0].Control == (5 | AHCI_COMMAND_HEADER_ATAPI | AHCI_COMMAND_HEADER_WRITE | 1 << 12 | ELEMENTS << 16));
}

static VOID TestDataTable(VOID)
{
    PSCATTER_GATHER_LIST List = NewList();
    PAHCI_PRD_TABLE_ENTRY Entry = Tables[4].Table.PrdTable;
    ULONG i;

    Reset(0);
    AtaAhciPreparePrdTable(&Channel, NewRequest(4, 0, REQUEST_FLAG_DATA_IN), List);
    for (i = 0; i < ELEMENTS; i++)
    {
        HOST_CHECK(Entry[i].DataBaseLow == List->Elements[i].Address.LowPart && Entry[i].DataBaseHigh == (ULONG)List->Elements[i].Address.HighPart);
        HOST_CHECK(Entry[i].ByteCount == ((List->Elements[i].Length - 1) | (i == ELEMENTS - 1 ? 0x80000000 : 0)));
    }
}

static VOID Start(ULONG Slot, ULONG Device, ULONG Flags)
{
    KIRQL Old = KeAcquireInterruptSpinLock(Controller.InterruptObject);

    Slots[Slot] = NewRequest(Slot, Device, Flags);
    HOST_CHECK(!AtaAhciStartIo(&Channel, Slots[Slot]));
    KeReleaseInterruptSpinLock(Controller.InterruptObject, Old);
    HOST_CHECK(PORT_REGISTER(PxCommandIssue) == 1UL << Slot);
    HOST_CHECK_MSG(Channel.PollingTimerDpc.DpcData != NULL, "a command is not polled");
    Channel.PollingTimerDpc.DpcData = NULL;
}

static VOID TestStart(VOID)
{
    Reset(CHANNEL_FLAG_IS_PMP | CHANNEL_FLAG_FBS_ENABLED);
    Channel.LastFbsDeviceNumber = 0;
    Start(3, 0, 0);
    HOST_CHECK(Channel.ActiveSlotsBitmap == 8 && !Channel.ActiveQueuedSlotsBitmap && !PORT_REGISTER(PxSataActive) && !PORT_REGISTER(PxFisSwitchingControl));
    Start(4, 2, REQUEST_FLAG_NCQ);
    HOST_CHECK(Channel.ActiveSlotsBitmap == 0x18 && Channel.ActiveQueuedSlotsBitmap == 0x10 && PORT_REGISTER(PxSataActive) == 0x10);
    HOST_CHECK(PORT_REGISTER(PxFisSwitchingControl) == (AHCI_FBS_ENABLE | 2 << AHCI_FBS_ISSUE_SHIFT) && Channel.LastFbsDeviceNumber == 2);
    PORT_REGISTER(PxFisSwitchingControl) = 0;
    Start(5, 2, REQUEST_FLAG_NCQ);
    HOST_CHECK(!PORT_REGISTER(PxFisSwitchingControl));
    Reset(0);
    Start(31, 0, REQUEST_FLAG_NCQ);
    HOST_CHECK(!PORT_REGISTER(PxFisSwitchingControl) && Channel.ActiveSlotsBitmap == 1UL << 31);
}

static BOOLEAN RaiseInterrupt(ULONG PortStatus)
{
    KIRQL Old = KeAcquireInterruptSpinLock(Controller.InterruptObject);
    BOOLEAN Ours;

    PORT_REGISTER(PxInterruptStatus) = PortStatus;
    PORT_REGISTER(PxSataError) = 0x55;
    HBA_REGISTER(HbaInterruptStatus) = PortStatus ? 1 << 2 | 1 << 7 : 0;
    Ours = AtaAhciHbaIsr(Controller.InterruptObject, &Controller);
    KeReleaseInterruptSpinLock(Controller.InterruptObject, Old);
    return Ours;
}

static VOID TestInterrupt(VOID)
{
    Reset(0);
    HOST_CHECK(!RaiseInterrupt(0) && !Completed);

    /* Two of three commands are done; one of them has moved fewer bytes */
    Start(0, 0, REQUEST_FLAG_DATA_IN | REQUEST_FLAG_SAVE_TASK_FILE);
    Start(1, 0, REQUEST_FLAG_DATA_OUT);
    Start(2, 0, 0);
    Requests[0].DataTransferLength = 1024;
    Headers[0].PrdByteCount = 512;
    PORT_REGISTER(PxCommandIssue) = 1 << 1;
    PORT_REGISTER(PxSataActive) = 0xFF;
    HOST_CHECK(RaiseInterrupt(AHCI_PXIRQ_DHRS) && Completed == 5 && Saved == 1);
    HOST_CHECK(Requests[0].SrbStatus == SRB_STATUS_DATA_OVERRUN && Requests[0].DataTransferLength == 512 && Requests[2].SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(Channel.ActiveSlotsBitmap == 2 && !FatalErrors && !StateChanges && !Notified);
    Completed = 0;
    Requests[1].DataTransferLength = Headers[1].PrdByteCount = 4096;
    PORT_REGISTER(PxCommandIssue) = 0;
    HOST_CHECK(RaiseInterrupt(AHCI_PXIRQ_DHRS) && Completed == 2 && Requests[1].SrbStatus == SRB_STATUS_SUCCESS && !Channel.ActiveSlotsBitmap);
    Completed = 0;
    HOST_CHECK(RaiseInterrupt(AHCI_PXIRQ_DHRS) && !Completed);

    /* Queued commands are done when their bits in the active register are gone, whatever they moved */
    Start(6, 0, REQUEST_FLAG_NCQ | REQUEST_FLAG_DATA_IN);
    Start(7, 0, REQUEST_FLAG_NCQ | REQUEST_FLAG_DATA_IN);
    Requests[6].DataTransferLength = 4096;
    Headers[6].PrdByteCount = 0;
    PORT_REGISTER(PxCommandIssue) = 0;
    PORT_REGISTER(PxSataActive) = 1 << 7;
    HOST_CHECK(RaiseInterrupt(AHCI_PXIRQ_SDBS) && Completed == 1 << 6 && Requests[6].SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(Requests[6].DataTransferLength == 4096 && Channel.ActiveQueuedSlotsBitmap == 1 << 7 && Channel.ActiveSlotsBitmap == 1 << 7 && !Notified);
    PORT_REGISTER(PxSataNotification) = 3;
    HOST_CHECK(RaiseInterrupt(AHCI_PXIRQ_SDBS) && Notified == 1);
    HOST_CHECK(RaiseInterrupt(AHCI_PXIRQ_PCS) && StateChanges == 1 && !FatalErrors);
    HOST_CHECK(RaiseInterrupt(AHCI_PXIRQ_TFES) && StateChanges == 1 && FatalErrors == 1);
}

static VOID RunPoll(VOID)
{
    KIRQL Old = KfRaiseIrql(DISPATCH_LEVEL);

    AtaAhciPollingTimerDpc(&Channel.PollingTimerDpc, &Channel, NULL, NULL);
    KeLowerIrql(Old);
}

static VOID TestPolling(VOID)
{
    Reset(0);
    RunPoll();
    HOST_CHECK(!HostTimerSet(&Channel.PollingTimer));
    Start(0, 0, 0);
    RunPoll();
    HOST_CHECK(!Completed && HostTimerSet(&Channel.PollingTimer));

    /* An interrupt that never came */
    PORT_REGISTER(PxCommandIssue) = 0;
    PORT_REGISTER(PxInterruptStatus) = AHCI_PXIRQ_DHRS;
    HBA_REGISTER(HbaInterruptStatus) = 0xFF;
    KeCancelTimer(&Channel.PollingTimer);
    RunPoll();
    HOST_CHECK(Completed == 1 && HBA_REGISTER(HbaInterruptStatus) == 1 << 2 && !HostTimerSet(&Channel.PollingTimer));
    Completed = 0;
    Start(0, 0, 0);
    PORT_REGISTER(PxCommandIssue) = PORT_REGISTER(PxInterruptStatus) = 0;
    HBA_REGISTER(HbaInterruptStatus) = 1 << 2;
    RunPoll();
    HOST_CHECK(Completed == 1);
    Start(0, 0, 0);
    AtaAhciStopPollingTimer(&Channel);
    HBA_REGISTER(HbaInterruptStatus) = 0;
    RunPoll();
    HOST_CHECK(!HostTimerSet(&Channel.PollingTimer));
}

int main(void)
{
    TestOneDeviceAtATime();
    TestSeveralDevices();
    TestTaskFile();
    TestPacket();
    TestDataTable();
    TestStart();
    TestInterrupt();
    TestPolling();
    return HOST_CHECK_DONE();
}
