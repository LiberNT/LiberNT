/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A SCSI adapter is started, scanned, asked by the PnP manager and removed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/scsiport/scsiport.h"
#include <hostrt.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAX_BUSES 8
#define MAX_TARGETS 64
#define INITIATOR 7

typedef enum { Absent, Present, NotSupported, IllegalRequest, Broken, BadFunction } ANSWER;

typedef struct _SIMULATED_UNIT
{
    ANSWER Answer;
    UCHAR Failures;     /* the first inquiries that fail */
    UCHAR Short;        /* an overrun after so many bytes */
    BOOLEAN Frozen;     /* the queue comes back frozen */
    ULONG Inquiries;
} SIMULATED_UNIT;

static SIMULATED_UNIT Units[MAX_BUSES][MAX_TARGETS][SCSI_MAXIMUM_LOGICAL_UNITS];
static DRIVER_OBJECT AdapterDriver, BusDriver;
static PDEVICE_OBJECT AdapterObject, BusObject;
static PSCSI_PORT_DEVICE_EXTENSION Adapter;
static ULONG Requests, NextRequests;
static BOOLEAN Pending;
extern LONG HostObjectReferences;

/* Every case has a process of its own */
static int CountPipe[2];

static VOID RunCase(PCSTR Name, VOID (*Case)(VOID))
{
    unsigned int Counts[2] = {0, 0};
    int Status = 0;
    pid_t Child;

    fflush(NULL);
    if (pipe(CountPipe) || (Child = fork()) < 0)
        HostFail("%s: no process", Name);
    if (!Child)
    {
        HostChecks = HostCheckFailures = 0;
        Case();
        Counts[0] = HostChecks;
        Counts[1] = HostCheckFailures;
        fflush(NULL);
        _exit(write(CountPipe[1], Counts, sizeof(Counts)) == sizeof(Counts) ? 0 : 3);
    }
    close(CountPipe[1]);
    waitpid(Child, &Status, 0);
    if (read(CountPipe[0], Counts, sizeof(Counts)) != sizeof(Counts) || Status)
    {
        Counts[0]++;
        Counts[1]++;
        fprintf(stderr, "%s: ended early, status %#x\n", Name, Status);
    }
    close(CountPipe[0]);
    HostChecks += Counts[0];
    HostCheckFailures += Counts[1];
    printf("%s: %u checks, %u failures\n", Name, Counts[0], Counts[1]);
}

#define RUN_CASE(Case) RunCase(#Case, Case)

/* Logical units that answer inquiries */
PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer, ULONG InputBufferLength, PVOID OutputBuffer,
                                         ULONG OutputBufferLength, BOOLEAN Internal, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp = IoAllocateIrp(2, FALSE);

    HOST_CHECK(Code == IOCTL_SCSI_EXECUTE_IN && Internal && !InputBufferLength);
    HOST_CHECK(OutputBufferLength == INQUIRYDATABUFFERSIZE && !KeReadStateEvent(Event));
    if (!Irp)
        return NULL;
    IoGetNextIrpStackLocation(Irp)->MajorFunction = IRP_MJ_SCSI;
    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    return Irp;
}

static NTSTATUS NTAPI UnitRequest(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PSCSI_REQUEST_BLOCK Srb = IoGetCurrentIrpStackLocation(Irp)->Parameters.Scsi.Srb;
    PSCSI_PORT_LUN_EXTENSION Extension = DeviceObject->DeviceExtension;
    SIMULATED_UNIT *Unit = &Units[Srb->PathId][Srb->TargetId][Srb->Lun];
    PINQUIRYDATA Inquiry = Srb->DataBuffer;
    PSENSE_DATA Sense = Srb->SenseInfoBuffer;
    NTSTATUS Status = STATUS_IO_DEVICE_ERROR;
    KIRQL Irql;

    Requests++;
    HOST_CHECK(Srb->Length == sizeof(*Srb) && Srb->Function == SRB_FUNCTION_EXECUTE_SCSI && Srb->OriginalRequest == Irp);
    HOST_CHECK(Srb->PathId == Extension->PathId && Srb->TargetId == Extension->TargetId && Srb->Lun == Extension->Lun);
    HOST_CHECK(Srb->SrbFlags == (SRB_FLAGS_DATA_IN | SRB_FLAGS_DISABLE_SYNCH_TRANSFER) && Srb->TimeOutValue == 4);
    HOST_CHECK(Srb->CdbLength == 6 && Srb->Cdb[0] == SCSIOP_INQUIRY && Srb->Cdb[1] >> 5 == Srb->Lun && Srb->Cdb[4] == INQUIRYDATABUFFERSIZE);
    HOST_CHECK(Srb->DataTransferLength == INQUIRYDATABUFFERSIZE && Srb->SenseInfoBufferLength == SENSE_BUFFER_SIZE);
    HOST_CHECK(Srb->PathId < MAX_BUSES && Srb->TargetId != INITIATOR && !Srb->SrbStatus);
    memset(Inquiry, 0x5A, INQUIRYDATABUFFERSIZE);
    memset(Sense, 0, SENSE_BUFFER_SIZE);

    if (Unit->Inquiries++ < Unit->Failures)
        Srb->SrbStatus = SRB_STATUS_ERROR;
    else if (Unit->Answer == Absent)
        Srb->SrbStatus = SRB_STATUS_SELECTION_TIMEOUT;
    else if (Unit->Answer == Broken)
        Srb->SrbStatus = SRB_STATUS_ERROR;
    else if (Unit->Answer == BadFunction)
        Srb->SrbStatus = SRB_STATUS_BAD_FUNCTION;
    else if (Unit->Answer == IllegalRequest)
    {
        Srb->SrbStatus = SRB_STATUS_ERROR | SRB_STATUS_AUTOSENSE_VALID;
        Sense->SenseKey = SCSI_SENSE_ILLEGAL_REQUEST;
    }
    else
    {
        Status = STATUS_SUCCESS;
        Srb->SrbStatus = SRB_STATUS_SUCCESS;
        Inquiry->DeviceType = 0;
        Inquiry->DeviceTypeQualifier = Unit->Answer == NotSupported ? DEVICE_QUALIFIER_NOT_SUPPORTED : 0;
        snprintf((char *)Inquiry->ProductId, sizeof(Inquiry->ProductId), "%u-%u-%u", Srb->PathId, Srb->TargetId, Srb->Lun);
        if (Unit->Short)
        {
            Srb->SrbStatus = SRB_STATUS_DATA_OVERRUN;
            Srb->DataTransferLength = Unit->Short;
        }
    }
    if (Unit->Frozen)
    {
        KeAcquireSpinLock(&Adapter->SpinLock, &Irql);
        Extension->Flags |= LUNEX_FROZEN_QUEUE;
        KeReleaseSpinLock(&Adapter->SpinLock, Irql);
        Srb->SrbStatus |= SRB_STATUS_QUEUE_FROZEN;
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    IoFreeIrp(Irp);
    return Pending ? STATUS_PENDING : Status;
}

VOID SpiGetNextRequestFromLun(PSCSI_PORT_DEVICE_EXTENSION DeviceExtension, PSCSI_PORT_LUN_EXTENSION LunExtension, PKIRQL OldIrql)
{
    HOST_CHECK(KeGetCurrentIrql() == DISPATCH_LEVEL && *OldIrql == PASSIVE_LEVEL);
    HOST_CHECK_MSG(!(LunExtension->Flags & LUNEX_FROZEN_QUEUE), "the queue stays frozen");
    NextRequests++;
    KeReleaseSpinLock(&DeviceExtension->SpinLock, *OldIrql);
}

/* The bus driver below the adapter */
static ULONG Forwarded, LastMinor;
static NTSTATUS BusStatus = STATUS_SUCCESS;
static PCWSTR BusIds;
static ULONG BusIdsLength;

static NTSTATUS NTAPI BusPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Forwarded++;
    LastMinor = Stack->MinorFunction;
    if (Stack->MinorFunction == IRP_MN_QUERY_ID && BusIds)
    {
        HOST_CHECK(!Irp->IoStatus.Information);
        Irp->IoStatus.Information = (ULONG_PTR)ExAllocatePoolWithTag(PagedPool, BusIdsLength, 'sdI ');
        memcpy((PVOID)Irp->IoStatus.Information, BusIds, BusIdsLength);
    }
    if (Stack->MinorFunction == IRP_MN_DEVICE_USAGE_NOTIFICATION)
        Irp->IoStatus.Status = BusStatus;
    return Irp->IoStatus.Status;
}

/* What the start and the removal of an adapter reach */
static CONFIGURATION_INFORMATION Configuration;
static LONG Timers, Links, Interfaces, EnabledInterfaces, BusKeys, CommonBuffers, Mappings, Connected, HwStarts, Dpcs;
static NTSTATUS LinkStatus, InterfaceStatus, EnableStatus;
static ULONG ConnectCalls, FailConnect;
static struct { ULONG Vector; KIRQL Irql, Synchronize; KINTERRUPT_MODE Mode; BOOLEAN Shared; KAFFINITY Affinity; } Interrupts[2];
static BOOLEAN HwResult = TRUE;
static WCHAR LinkText[64];

PCONFIGURATION_INFORMATION NTAPI IoGetConfigurationInformation(VOID) { return &Configuration; }
VOID NTAPI IoStartTimer(PDEVICE_OBJECT DeviceObject) { Timers++; }
VOID NTAPI IoStopTimer(PDEVICE_OBJECT DeviceObject) { Timers = 0; }
NTSTATUS RegistryInitAdapterKey(PSCSI_PORT_DEVICE_EXTENSION DeviceExtension) { return STATUS_ACCESS_DENIED; }
NTSTATUS NTAPI ZwDeleteKey(HANDLE Handle) { BusKeys -= 100; return STATUS_SUCCESS; }
NTSTATUS NTAPI ZwClose(HANDLE Handle) { BusKeys--; return STATUS_SUCCESS; }
VOID NTAPI MmUnmapIoSpace(PVOID Address, SIZE_T Size) { Mappings--; }

NTSTATUS NTAPI IoCreateSymbolicLink(PUNICODE_STRING Name, PUNICODE_STRING Target)
{
    HOST_CHECK(Target == &Adapter->DeviceName);
    wcscpy(LinkText, Name->Buffer);
    Links += NT_SUCCESS(LinkStatus);
    return LinkStatus;
}

NTSTATUS NTAPI IoDeleteSymbolicLink(PUNICODE_STRING Name)
{
    HOST_CHECK(!LinkText[0] || !wcscmp(Name->Buffer, LinkText));
    Links = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT Pdo, const GUID *Class, PUNICODE_STRING Reference, PUNICODE_STRING Name)
{
    if (!NT_SUCCESS(InterfaceStatus))
        return InterfaceStatus;
    Name->Buffer = ExAllocatePoolWithTag(PagedPool, 32, 'eman');
    Name->Length = Name->MaximumLength = 32;
    Interfaces++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoSetDeviceInterfaceState(PUNICODE_STRING Name, BOOLEAN Enable)
{
    if (NT_SUCCESS(EnableStatus))
        EnabledInterfaces += Enable ? 1 : -1;
    return EnableStatus;
}

ULONG NTAPI HalGetInterruptVector(INTERFACE_TYPE Type, ULONG BusNumber, ULONG Level, ULONG Vector, PKIRQL Irql, PKAFFINITY Affinity)
{
    HOST_CHECK(Type == PCIBus && BusNumber == 2);
    *Irql = (KIRQL)Level;
    *Affinity = Level * 16;
    return Vector + 0x100;
}

NTSTATUS NTAPI IoConnectInterrupt(PKINTERRUPT *Interrupt, PKSERVICE_ROUTINE Routine, PVOID Context, PKSPIN_LOCK Lock, ULONG Vector, KIRQL Irql,
                                  KIRQL SynchronizeIrql, KINTERRUPT_MODE Mode, BOOLEAN Share, KAFFINITY Affinity, BOOLEAN Floating)
{
    HOST_CHECK(Context == Adapter && Lock == &Adapter->IrqLock && !Floating && ConnectCalls < 2);
    Interrupts[ConnectCalls].Vector = Vector;
    Interrupts[ConnectCalls].Irql = Irql;
    Interrupts[ConnectCalls].Synchronize = SynchronizeIrql;
    Interrupts[ConnectCalls].Mode = Mode;
    Interrupts[ConnectCalls].Shared = Share;
    Interrupts[ConnectCalls].Affinity = Affinity;
    if (++ConnectCalls == FailConnect)
        return STATUS_INVALID_PARAMETER;
    *Interrupt = (PKINTERRUPT)&Interrupts[ConnectCalls - 1];
    Connected++;
    return STATUS_SUCCESS;
}

VOID NTAPI IoDisconnectInterrupt(PKINTERRUPT Interrupt) { HOST_CHECK(Interrupt != NULL); Connected--; }

static VOID NTAPI FreeCommonBuffer(PDMA_ADAPTER DmaAdapter, ULONG Length, PHYSICAL_ADDRESS Address, PVOID Buffer, BOOLEAN Cached)
{
    HOST_CHECK(Length == 64 && Buffer == Adapter->SrbExtensionBuffer && !Cached);
    CommonBuffers--;
}

static DMA_OPERATIONS DmaOperations = { .Size = sizeof(DmaOperations), .FreeCommonBuffer = FreeCommonBuffer };
static DMA_ADAPTER DmaAdapter = { .Version = 1, .Size = sizeof(DmaAdapter), .DmaOperations = &DmaOperations };

BOOLEAN NTAPI ScsiPortIsr(PKINTERRUPT Interrupt, PVOID Context) { return FALSE; }

VOID NTAPI ScsiPortDpcForIsr(PKDPC Dpc, PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    HOST_CHECK(DeviceObject == AdapterObject && KeGetCurrentIrql() == DISPATCH_LEVEL);
    Dpcs++;
}

static BOOLEAN NTAPI HwInitialize(PVOID Extension)
{
    HOST_CHECK(Extension == Adapter->MiniPortDeviceExtension && KeGetCurrentIrql() > DISPATCH_LEVEL);
    HwStarts++;
    return HwResult;
}

static VOID CreateAdapter(UCHAR Buses, UCHAR Targets)
{
    ULONG i;

    AdapterDriver.MajorFunction[IRP_MJ_SCSI] = UnitRequest;
    BusDriver.MajorFunction[IRP_MJ_PNP] = BusPnp;
    IoCreateDevice(&BusDriver, 0, NULL, FILE_DEVICE_BUS_EXTENDER, 0, FALSE, &BusObject);
    IoCreateDevice(&AdapterDriver, sizeof(*Adapter) + 16, NULL, FILE_DEVICE_CONTROLLER, 0, FALSE, &AdapterObject);
    Adapter = AdapterObject->DeviceExtension;
    Adapter->Common.IsFDO = TRUE;
    Adapter->Common.DeviceObject = AdapterObject;
    Adapter->Common.LowerDevice = IoAttachDeviceToDeviceStack(AdapterObject, BusObject);
    Adapter->PortConfig = ExAllocatePoolZero(NonPagedPool, sizeof(*Adapter->PortConfig), TAG_SCSIPORT);
    Adapter->PortConfig->MaximumNumberOfTargets = Targets;
    Adapter->PortConfig->MaximumNumberOfLogicalUnits = SCSI_MAXIMUM_LOGICAL_UNITS;
    Adapter->PortConfig->AdapterInterfaceType = PCIBus;
    Adapter->PortConfig->SystemIoBusNumber = 2;
    Adapter->MaxLunCount = SCSI_MAXIMUM_LOGICAL_UNITS;
    Adapter->NumberOfBuses = Buses;
    Adapter->Buses = ExAllocatePoolZero(NonPagedPool, Buses * sizeof(*Adapter->Buses), TAG_SCSIPORT);
    Adapter->PortNumber = 4294967295;
    Adapter->HwInitialize = HwInitialize;
    KeInitializeSpinLock(&Adapter->SpinLock);
    KeInitializeTimer(&Adapter->MiniportTimer);
    for (i = 0; i < Buses; i++)
    {
        Adapter->Buses[i].BusIdentifier = INITIATOR;
        InitializeListHead(&Adapter->Buses[i].LunsListHead);
    }
    Configuration.ScsiPortCount = 3;
}

static ULONG CountObjects(VOID)
{
    PDEVICE_OBJECT DeviceObject;
    ULONG Count = 0;

    for (DeviceObject = AdapterDriver.DeviceObject; DeviceObject; DeviceObject = DeviceObject->NextDevice)
        Count += DeviceObject != AdapterObject;
    return Count;
}

static VOID CheckUnits(PCSTR What, const CHAR *Expected)
{
    CHAR Found[256] = "";
    PLIST_ENTRY Entry;
    ULONG i, OnBus, Total = 0;

    for (i = 0; i < Adapter->NumberOfBuses; i++)
    {
        OnBus = 0;
        for (Entry = Adapter->Buses[i].LunsListHead.Flink; Entry != &Adapter->Buses[i].LunsListHead; Entry = Entry->Flink)
        {
            PSCSI_PORT_LUN_EXTENSION Unit = CONTAINING_RECORD(Entry, SCSI_PORT_LUN_EXTENSION, LunEntry);
            CHAR Name[32];

            snprintf(Name, sizeof(Name), "%u-%u-%u", Unit->PathId, Unit->TargetId, Unit->Lun);
            HOST_CHECK(!strcmp((char *)Unit->InquiryData.ProductId, Name));
            snprintf(Found + strlen(Found), sizeof(Found) - strlen(Found), "%s ", Name);
            OnBus++;
        }
        HOST_CHECK(Adapter->Buses[i].LogicalUnitsCount == OnBus);
        Total += OnBus;
    }
    HOST_CHECK_MSG(!strcmp(Found, Expected), "%s: found %s, not %s", What, Found, Expected);
    HOST_CHECK(Adapter->TotalLUCount == Total);
    HOST_CHECK_MSG(CountObjects() == Total, "%s: %u device objects for %u units", What, CountObjects(), Total);
}

static ULONG Scan(VOID)
{
    Requests = 0;
    FdoScanAdapter(Adapter);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    return Requests;
}

static VOID TestScan(VOID)
{
    CreateAdapter(2, 8);
    Units[0][0][0].Answer = Units[0][0][1].Answer = Units[0][3][0].Answer = Units[1][2][0].Answer = Present;
    Units[0][INITIATOR][0].Answer = Present;
    Units[0][0][2].Answer = NotSupported;
    Units[0][0][3].Answer = IllegalRequest;
    Units[0][0][4].Answer = Present;
    /* Target 0: up to the first unit that does not answer; targets 2 and 3: two; the other eleven: one */
    HOST_CHECK(Scan() == 6 + 2 + 2 + 11);
    CheckUnits("scan", "0-0-0 0-0-1 0-0-4 0-3-0 1-2-0 ");
}

static VOID TestPendingRequests(VOID)
{
    CreateAdapter(1, 8);
    Pending = TRUE;
    Units[0][5][0].Answer = Present;
    Scan();
    CheckUnits("scan with requests that pend", "0-5-0 ");
}

static VOID TestNewUnit(VOID)
{
    CreateAdapter(1, 8);
    Units[0][0][0].Answer = Units[0][0][1].Answer = Present;
    Scan();
    CheckUnits("first scan", "0-0-0 0-0-1 ");
    Scan();
    CheckUnits("second scan", "0-0-0 0-0-1 ");
    Units[0][0][2].Answer = Units[0][4][0].Answer = Present;
    Scan();
    CheckUnits("scan with two new units", "0-0-0 0-0-1 0-0-2 0-4-0 ");
}

static VOID TestLostUnit(VOID)
{
    CreateAdapter(1, 8);
    Units[0][0][0].Answer = Units[0][1][0].Answer = Present;
    Scan();
    Units[0][0][0].Answer = Absent;
    Scan();
    CheckUnits("scan without the first unit", "0-0-0 0-1-0 ");
    Units[0][0][0].Answer = Present;
    Units[0][1][0].Answer = Absent;
    Scan();
    CheckUnits("scan without the second unit", "0-0-0 0-1-0 ");
}

static VOID TestRetries(VOID)
{
    CreateAdapter(1, 5);
    Units[0][0][0].Answer = Present;
    Units[0][0][0].Failures = 2;
    Units[0][1][0].Answer = Present;
    Units[0][1][0].Failures = 3;
    Units[0][2][0].Answer = BadFunction;
    Units[0][2][1].Answer = Present;
    Units[0][3][0].Answer = Broken;
    Units[0][3][1].Answer = Present;
    Scan();
    CheckUnits("scan with failures", "0-0-0 0-2-1 ");
    HOST_CHECK(Units[0][0][0].Inquiries == 3 && Units[0][1][0].Inquiries == 3 && Units[0][1][1].Inquiries == 0);
    HOST_CHECK(Units[0][2][0].Inquiries == 3 && Units[0][3][0].Inquiries == 3 && Units[0][3][1].Inquiries == 0);
    HOST_CHECK(Units[0][4][0].Inquiries == 1);
}

static VOID TestShortAnswer(VOID)
{
    PSCSI_PORT_LUN_EXTENSION Unit;

    CreateAdapter(1, 1);
    Units[0][0][0].Answer = Present;
    Units[0][0][0].Short = 24;
    Scan();
    CheckUnits("scan with a short answer", "0-0-0 ");
    Unit = CONTAINING_RECORD(Adapter->Buses[0].LunsListHead.Flink, SCSI_PORT_LUN_EXTENSION, LunEntry);
    HOST_CHECK(((PUCHAR)&Unit->InquiryData)[23] == 0x5A && ((PUCHAR)&Unit->InquiryData)[24] == 0);
}

static VOID TestFrozenQueue(VOID)
{
    CreateAdapter(1, 2);
    Units[0][0][0].Answer = Units[0][1][0].Answer = Present;
    Units[0][0][0].Short = 36;
    Units[0][0][0].Frozen = TRUE;
    Units[0][1][0].Failures = 1;
    Units[0][1][0].Frozen = TRUE;
    Scan();
    HOST_CHECK(NextRequests >= 2);
    CheckUnits("scan with frozen queues", "0-0-0 0-1-0 ");
}

static VOID TestScanWithoutMemory(VOID)
{
    ULONG i, Blocks;

    CreateAdapter(1, 2);
    Units[0][0][0].Answer = Present;
    for (i = 0; i < 8; i++)
    {
        Blocks = HostPoolAllocations - HostPoolFrees;
        HostPoolFailAfter = i;
        Scan();
        HostPoolFailAfter = -1;
        HOST_CHECK(Adapter->TotalLUCount <= 1);
        HOST_CHECK_MSG(CountObjects() == Adapter->TotalLUCount, "allocation %u: %u device objects for %u units", i, CountObjects(), Adapter->TotalLUCount);
        HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees - Blocks <= 1, "allocation %u: %u blocks are left", i, HostPoolAllocations - HostPoolFrees - Blocks);
    }
    Scan();
    CheckUnits("scan with memory", "0-0-0 ");
}

static PIRP CreatePnp(UCHAR Minor)
{
    PIRP Irp = HostAllocateIrp(3);
    PIO_STACK_LOCATION Stack;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = Minor;
    Stack->DeviceObject = AdapterObject;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Forwarded = HostCompletedIrps = 0;
    return Irp;
}

static NTSTATUS QueryRelations(DEVICE_RELATION_TYPE Type, PDEVICE_RELATIONS *Relations)
{
    PIRP Irp = CreatePnp(IRP_MN_QUERY_DEVICE_RELATIONS);
    NTSTATUS Status;

    IoGetCurrentIrpStackLocation(Irp)->Parameters.QueryDeviceRelations.Type = Type;
    Status = FdoDispatchPnp(AdapterObject, Irp);
    HOST_CHECK(Status == Irp->IoStatus.Status && Forwarded != (Irp->CurrentLocation > Irp->StackCount));
    *Relations = (PDEVICE_RELATIONS)Irp->IoStatus.Information;
    return Status;
}

static VOID TestRelations(VOID)
{
    PDEVICE_RELATIONS Relations;
    ULONG i;

    CreateAdapter(2, 8);
    HOST_CHECK(QueryRelations(BusRelations, &Relations) == STATUS_SUCCESS && Relations && !Relations->Count);
    Units[0][1][0].Answer = Units[0][2][0].Answer = Units[1][1][0].Answer = Present;
    HOST_CHECK(QueryRelations(BusRelations, &Relations) == STATUS_SUCCESS && Relations->Count == 3 && Forwarded == 1);
    HOST_CHECK(HostObjectReferences == 3);
    for (i = 0; i < 3; i++)
    {
        PSCSI_PORT_LUN_EXTENSION Unit = Relations->Objects[i]->DeviceExtension;

        HOST_CHECK(Unit->PathId == i / 2 && Unit->TargetId == (i == 1 ? 2 : 1) && Unit->Lun == 0);
    }
    Requests = 0;
    HOST_CHECK(QueryRelations(EjectionRelations, &Relations) == STATUS_NOT_SUPPORTED && !Relations && !Requests && Forwarded == 1);
}

static VOID TestRelationsWithoutMemory(VOID)
{
    PDEVICE_RELATIONS Relations;

    /* Without a target the list of the units is the only allocation */
    CreateAdapter(1, 0);
    HostPoolFailAfter = 0;
    HOST_CHECK(QueryRelations(BusRelations, &Relations) == STATUS_INSUFFICIENT_RESOURCES && !Relations && !Forwarded);
}

static VOID TestManyUnits(VOID)
{
    PDEVICE_RELATIONS Relations;
    ULONG i, j;

    CreateAdapter(MAX_BUSES, MAX_TARGETS);
    for (i = 0; i < MAX_BUSES; i++)
    {
        for (j = 0; j < MAX_TARGETS; j++)
            Units[i][j][0].Answer = Present;
    }
    HOST_CHECK(QueryRelations(BusRelations, &Relations) == STATUS_SUCCESS);
    HOST_CHECK(Relations->Count == Adapter->TotalLUCount && Relations->Count == CountObjects() && Relations->Count == 255);
}

static NTSTATUS SendUsage(DEVICE_USAGE_NOTIFICATION_TYPE Type, BOOLEAN InPath)
{
    PIRP Irp = CreatePnp(IRP_MN_DEVICE_USAGE_NOTIFICATION);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    Stack->Parameters.UsageNotification.Type = Type;
    Stack->Parameters.UsageNotification.InPath = InPath;
    Status = FdoDispatchPnp(AdapterObject, Irp);
    HOST_CHECK(Forwarded == 1 && HostCompletedIrps == 1 && Irp->IoStatus.Status == Status);
    return Status;
}

static ULONG_PTR QueryState(VOID)
{
    PIRP Irp = CreatePnp(IRP_MN_QUERY_PNP_DEVICE_STATE);
    NTSTATUS Status;

    Irp->IoStatus.Information = PNP_DEVICE_FAILED;
    Status = FdoDispatchPnp(AdapterObject, Irp);
    HOST_CHECK(Forwarded == 1 && !HostCompletedIrps);
    HOST_CHECK(Status == (Irp->IoStatus.Information & PNP_DEVICE_NOT_DISABLEABLE ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED));
    return Irp->IoStatus.Information;
}

static VOID TestUsage(VOID)
{
    static const DEVICE_USAGE_NOTIFICATION_TYPE Types[] = { DeviceUsageTypePaging, DeviceUsageTypeHibernation, DeviceUsageTypeDumpFile };
    ULONG i;

    CreateAdapter(1, 1);
    HOST_CHECK(QueryState() == PNP_DEVICE_FAILED);
    for (i = 0; i < RTL_NUMBER_OF(Types); i++)
    {
        HOST_CHECK(SendUsage(Types[i], TRUE) == STATUS_SUCCESS && SendUsage(Types[i], TRUE) == STATUS_SUCCESS);
        HOST_CHECK(Adapter->Usage.PagingFiles == (i == 0 ? 2 : 0) && Adapter->Usage.HibernationFiles == (i == 1 ? 2 : 0));
        HOST_CHECK(Adapter->Usage.DumpFiles == (i == 2 ? 2 : 0));
        HOST_CHECK(QueryState() == (PNP_DEVICE_FAILED | PNP_DEVICE_NOT_DISABLEABLE));
        HOST_CHECK(SendUsage(Types[i], FALSE) == STATUS_SUCCESS && SendUsage(Types[i], FALSE) == STATUS_SUCCESS);
        HOST_CHECK(QueryState() == PNP_DEVICE_FAILED);
    }
    HOST_CHECK(SendUsage(DeviceUsageTypeUndefined, TRUE) == STATUS_SUCCESS && !SpiIsInUsagePath(&Adapter->Usage));
    BusStatus = STATUS_DEVICE_BUSY;
    HOST_CHECK(SendUsage(DeviceUsageTypePaging, TRUE) == STATUS_DEVICE_BUSY && !SpiIsInUsagePath(&Adapter->Usage));
}

static NTSTATUS QueryId(BUS_QUERY_ID_TYPE Type, PCWSTR Ids, ULONG Length, PWSTR *Result)
{
    PIRP Irp = CreatePnp(IRP_MN_QUERY_ID);
    NTSTATUS Status;

    BusIds = Ids;
    BusIdsLength = Length;
    IoGetCurrentIrpStackLocation(Irp)->Parameters.QueryId.IdType = Type;
    Status = FdoDispatchPnp(AdapterObject, Irp);
    HOST_CHECK(Forwarded == 1 && Status == Irp->IoStatus.Status);
    *Result = (PWSTR)Irp->IoStatus.Information;
    return Status;
}

static VOID TestIds(VOID)
{
    static const WCHAR Own[] = L"GEN_SCSIADAPTER\0", Below[] = L"PCI\\ONE\0PCI\\TWO\0", Both[] = L"PCI\\ONE\0PCI\\TWO\0GEN_SCSIADAPTER\0";
    PWSTR Ids;

    CreateAdapter(1, 1);
    HOST_CHECK(QueryId(BusQueryCompatibleIDs, NULL, 0, &Ids) == STATUS_SUCCESS && HostCompletedIrps == 1);
    HOST_CHECK(!memcmp(Ids, Own, sizeof(Own)));
    HOST_CHECK(QueryId(BusQueryCompatibleIDs, Below, sizeof(Below), &Ids) == STATUS_SUCCESS && HostCompletedIrps == 1);
    HOST_CHECK(!memcmp(Ids, Both, sizeof(Both)));
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == 6);
    HOST_CHECK(QueryId(BusQueryDeviceID, Below, sizeof(Below), &Ids) == STATUS_NOT_SUPPORTED && !HostCompletedIrps);
    HOST_CHECK(!memcmp(Ids, Below, sizeof(Below)));
    HostPoolFailAfter = 1;
    HOST_CHECK(QueryId(BusQueryCompatibleIDs, Below, sizeof(Below), &Ids) == STATUS_INSUFFICIENT_RESOURCES && HostCompletedIrps == 1);
}

static VOID TestOtherPnp(VOID)
{
    CreateAdapter(1, 1);
    HOST_CHECK(FdoDispatchPnp(AdapterObject, CreatePnp(IRP_MN_START_DEVICE)) == STATUS_SUCCESS && !Forwarded && HostCompletedIrps == 1);
    HOST_CHECK(FdoDispatchPnp(AdapterObject, CreatePnp(IRP_MN_QUERY_REMOVE_DEVICE)) == STATUS_NOT_SUPPORTED && !HostCompletedIrps);
    HOST_CHECK(Forwarded == 1 && LastMinor == IRP_MN_QUERY_REMOVE_DEVICE);
}

/* The start of the hardware */
static VOID SetInterrupt(ULONG Level, ULONG Vector, KINTERRUPT_MODE Mode, ULONG Level2, ULONG Vector2, KINTERRUPT_MODE Mode2)
{
    PPORT_CONFIGURATION_INFORMATION Config = Adapter->PortConfig;

    Adapter->HwInterrupt = (PHW_INTERRUPT)1;
    Config->BusInterruptLevel = Level;
    Config->BusInterruptVector = Vector;
    Config->InterruptMode = Mode;
    Config->BusInterruptLevel2 = Level2;
    Config->BusInterruptVector2 = Vector2;
    Config->InterruptMode2 = Mode2;
}

static VOID TestHardwareStart(VOID)
{
    ACCESS_RANGE Ranges[1] = {{ .RangeStart.LowPart = 0xE000 }};

    CreateAdapter(1, 1);
    SetInterrupt(5, 11, LevelSensitive, 0, 0, Latched);
    Adapter->PortConfig->NumberOfAccessRanges = 1;
    Adapter->PortConfig->AccessRanges = &Ranges;
    HOST_CHECK(FdoCallHWInitialize(Adapter) == STATUS_SUCCESS && HwStarts == 1 && !Dpcs && Connected == 1);
    HOST_CHECK(Interrupts[0].Vector == 0x10B && Interrupts[0].Irql == 5 && Interrupts[0].Synchronize == 5);
    HOST_CHECK(Interrupts[0].Mode == LevelSensitive && Interrupts[0].Shared && Interrupts[0].Affinity == 80);
    HOST_CHECK(Adapter->InterruptCount == 1 && Adapter->InterruptLevel[0] == 5 && Adapter->IoAddress == 0xE000);
    HOST_CHECK(Adapter->Flags == SCSI_PORT_DISCONNECT_ALLOWED && Adapter->ActiveRequestCounter == -1 && !Adapter->MapRegisters);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
}

static VOID TestTwoInterrupts(VOID)
{
    CreateAdapter(1, 1);
    SetInterrupt(5, 11, Latched, 9, 12, LevelSensitive);
    Adapter->AdapterObject = (PADAPTER_OBJECT)1;
    Adapter->PortConfig->Master = Adapter->PortConfig->NeedPhysicalAddresses = TRUE;
    Adapter->InterruptData.Flags = SCSI_PORT_NOTIFICATION_NEEDED;
    HOST_CHECK(FdoCallHWInitialize(Adapter) == STATUS_SUCCESS && Connected == 2 && Dpcs == 1 && Adapter->InterruptCount == 2);
    HOST_CHECK(Interrupts[0].Synchronize == 9 && Interrupts[1].Synchronize == 9 && !Interrupts[0].Shared && Interrupts[1].Shared);
    HOST_CHECK(Interrupts[1].Vector == 0x10C && Interrupts[1].Irql == 9 && Adapter->MapRegisters);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
}

static VOID TestFailedHardwareStart(VOID)
{
    CreateAdapter(1, 1);
    SetInterrupt(9, 11, Latched, 5, 12, Latched);
    FailConnect = 2;
    HOST_CHECK(FdoCallHWInitialize(Adapter) == STATUS_INVALID_PARAMETER && !HwStarts && Connected == 1);
    HOST_CHECK(Interrupts[0].Synchronize == 9);
    HOST_CHECK(FdoRemoveAdapter(Adapter) == STATUS_SUCCESS && !Connected);
    CreateAdapter(1, 1);
    SetInterrupt(9, 11, Latched, 0, 0, Latched);
    FailConnect = ConnectCalls = 0;
    HwResult = FALSE;
    HOST_CHECK(FdoCallHWInitialize(Adapter) == STATUS_ADAPTER_HARDWARE_ERROR && HwStarts == 1 && KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK(FdoRemoveAdapter(Adapter) == STATUS_SUCCESS && !Connected);
}

static VOID TestNoInterrupt(VOID)
{
    CreateAdapter(1, 1);
    HOST_CHECK(FdoCallHWInitialize(Adapter) == STATUS_NOT_SUPPORTED && !HwStarts && !Connected);
    HOST_CHECK(FdoRemoveAdapter(Adapter) == STATUS_SUCCESS);
}

/* From here on the blocks of the pool must come back when the adapter is removed */
static VOID CheckRemoval(LONG Blocks)
{
    HOST_CHECK(FdoRemoveAdapter(Adapter) == STATUS_SUCCESS);
    HOST_CHECK(!Timers && !Links && !EnabledInterfaces && !Connected && !CommonBuffers && !Mappings && Configuration.ScsiPortCount == 3);
    HOST_CHECK(!BusObject->AttachedDevice && !AdapterDriver.DeviceObject);
    /* Only the object of the bus driver is left */
    HOST_CHECK_MSG((LONG)(HostPoolAllocations - HostPoolFrees) == Blocks + 1, "%d blocks are left", (int)(HostPoolAllocations - HostPoolFrees - Blocks - 1));
}

static VOID TestStartAndRemoval(VOID)
{
    static CHAR Mapped[2];
    ULONG i;

    CreateAdapter(2, 1);
    SetInterrupt(5, 11, LevelSensitive, 6, 12, LevelSensitive);
    HOST_CHECK(NT_SUCCESS(FdoCallHWInitialize(Adapter)));
    HOST_CHECK(FdoStartAdapter(Adapter) == STATUS_SUCCESS);
    HOST_CHECK(Timers == 1 && Links == 1 && Interfaces == 1 && EnabledInterfaces == 1 && Configuration.ScsiPortCount == 4 && Adapter->DeviceStarted);
    HOST_CHECK(!wcscmp(LinkText, L"\\??\\Scsi4294967295:"));
    Adapter->Buses[1].RegistryMapKey = (HANDLE)4;
    Adapter->SrbExtensionBuffer = ExAllocatePoolWithTag(NonPagedPool, 64, TAG_SCSIPORT);
    Adapter->CommonBufferLength = 64;
    Adapter->SrbInfo = ExAllocatePoolWithTag(NonPagedPool, 64, TAG_SCSIPORT);
    for (i = 0; i < RTL_NUMBER_OF(Mapped); i++)
    {
        PMAPPED_ADDRESS Mapping = ExAllocatePoolZero(NonPagedPool, sizeof(*Mapping), TAG_SCSIPORT);

        Mapping->NextMappedAddress = Adapter->MappedAddressList;
        Mapping->MappedAddress = &Mapped[i];
        Mapping->NumberOfBytes = 1;
        Adapter->MappedAddressList = Mapping;
        Mappings++;
    }
    CheckRemoval(0);
    HOST_CHECK(BusKeys == -101);
}

static VOID TestRemovalWithDmaBuffer(VOID)
{
    CreateAdapter(1, 1);
    Adapter->AdapterObject = (PADAPTER_OBJECT)&DmaAdapter;
    Adapter->SrbExtensionBuffer = Adapter;
    Adapter->CommonBufferLength = 64;
    CommonBuffers = 1;
    CheckRemoval(0);
}

static VOID TestFailedStart(VOID)
{
    CreateAdapter(1, 1);
    LinkStatus = STATUS_OBJECT_NAME_COLLISION;
    HOST_CHECK(FdoStartAdapter(Adapter) == STATUS_OBJECT_NAME_COLLISION && !Adapter->DeviceStarted && Configuration.ScsiPortCount == 3);
    CheckRemoval(0);
}

static VOID TestStartWithoutInterface(VOID)
{
    CreateAdapter(1, 1);
    InterfaceStatus = STATUS_INVALID_PARAMETER;
    HOST_CHECK(FdoStartAdapter(Adapter) == STATUS_SUCCESS && !Interfaces && Adapter->DeviceStarted);
    CheckRemoval(0);
}

/* The notification that a unit passes to its adapter */
PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG Major, PDEVICE_OBJECT DeviceObject, PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset, PKEVENT Event,
                                        PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp;

    HOST_CHECK(Major == IRP_MJ_PNP && DeviceObject == AdapterObject && !Buffer && !Length);
    Irp = IoAllocateIrp(3, FALSE);
    if (Irp)
    {
        Irp->UserEvent = Event;
        Irp->UserIosb = IoStatusBlock;
    }
    return Irp;
}

static NTSTATUS NTAPI PendPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    HOST_CHECK(Irp->IoStatus.Status == STATUS_NOT_SUPPORTED);
    FdoDispatchPnp(DeviceObject, Irp);
    return STATUS_PENDING;
}

static VOID TestNotification(VOID)
{
    CreateAdapter(1, 1);
    AdapterDriver.MajorFunction[IRP_MJ_PNP] = PendPnp;
    HOST_CHECK(SpiSendDeviceUsageNotification(BusObject, DeviceUsageTypeDumpFile, TRUE) == STATUS_SUCCESS && Adapter->Usage.DumpFiles == 1);
    HOST_CHECK(SpiSendDeviceUsageNotification(BusObject, DeviceUsageTypeDumpFile, FALSE) == STATUS_SUCCESS && !Adapter->Usage.DumpFiles);
    BusStatus = STATUS_DEVICE_BUSY;
    HOST_CHECK(SpiSendDeviceUsageNotification(BusObject, DeviceUsageTypeDumpFile, TRUE) == STATUS_DEVICE_BUSY && !Adapter->Usage.DumpFiles);
    HostPoolFailAfter = 0;
    HOST_CHECK(SpiSendDeviceUsageNotification(BusObject, DeviceUsageTypeDumpFile, TRUE) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!HostObjectReferences);
}

int main(void)
{
    RUN_CASE(TestScan);
    RUN_CASE(TestPendingRequests);
    RUN_CASE(TestNewUnit);
    RUN_CASE(TestLostUnit);
    RUN_CASE(TestRetries);
    RUN_CASE(TestShortAnswer);
    RUN_CASE(TestFrozenQueue);
    RUN_CASE(TestScanWithoutMemory);
    RUN_CASE(TestRelations);
    RUN_CASE(TestRelationsWithoutMemory);
    RUN_CASE(TestManyUnits);
    RUN_CASE(TestUsage);
    RUN_CASE(TestIds);
    RUN_CASE(TestOtherPnp);
    RUN_CASE(TestHardwareStart);
    RUN_CASE(TestTwoInterrupts);
    RUN_CASE(TestFailedHardwareStart);
    RUN_CASE(TestNoInterrupt);
    RUN_CASE(TestStartAndRemoval);
    RUN_CASE(TestRemovalWithDmaBuffer);
    RUN_CASE(TestFailedStart);
    RUN_CASE(TestStartWithoutInterface);
    RUN_CASE(TestNotification);
    return HOST_CHECK_DONE();
}
