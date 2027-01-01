/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The object of an ATA device is created and freed, and the PnP manager asks it who it is
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/atapi.h"
#include <hostrt.h>
#include <string.h>

extern LONG HostPoolFailAfter;
extern ULONG HostPoolAllocations, HostPoolFrees;

#define PORT 2

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Fdo, Filter;
static ATAPORT_CHANNEL_EXTENSION Channel;
static PDEVICE_OBJECT Pdo;
static PATAPORT_DEVICE_EXTENSION Disk;

/* The kernel around the driver */
static WCHAR LastName[80];
static ULONG LastType, LastCharacteristics, LastSize, Deletes, StateChanges, IdleEnds;
static BOOLEAN ObjectFails;
static LONG References;

NTSTATUS IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG ExtensionSize, PUNICODE_STRING Name, ULONG Type, ULONG Characteristics, BOOLEAN Exclusive,
                        PDEVICE_OBJECT *DeviceObject)
{
    PDEVICE_OBJECT Device;

    HOST_CHECK(DriverObject == &Driver && !Exclusive);
    HOST_CHECK(Name->Length < sizeof(LastName) && Name->Length + sizeof(WCHAR) <= Name->MaximumLength);
    memcpy(LastName, Name->Buffer, Name->Length);
    LastName[Name->Length / sizeof(WCHAR)] = 0;
    LastType = Type;
    LastCharacteristics = Characteristics;
    LastSize = ExtensionSize;
    if (ObjectFails)
        return STATUS_OBJECT_NAME_COLLISION;
    Device = calloc(1, sizeof(*Device) + ExtensionSize);
    Device->Type = IO_TYPE_DEVICE;
    Device->DriverObject = DriverObject;
    Device->DeviceExtension = Device + 1;
    Device->Flags = DO_DEVICE_INITIALIZING;
    Device->StackSize = 1;
    *DeviceObject = Device;
    return STATUS_SUCCESS;
}
VOID IoDeleteDevice(PDEVICE_OBJECT DeviceObject)
{
    Deletes++;
    free(DeviceObject);
}
LONG_PTR ObfReferenceObject(PVOID Object) { return ++References; }
LONG_PTR ObfDereferenceObject(PVOID Object) { return --References; }
VOID IoInvalidateDeviceState(PDEVICE_OBJECT DeviceObject) { StateChanges += DeviceObject == Pdo; }
PULONG PoRegisterDeviceForIdleDetection(PDEVICE_OBJECT DeviceObject, ULONG ConservationIdleTime, ULONG PerformanceIdleTime, DEVICE_POWER_STATE State)
{
    IdleEnds += !ConservationIdleTime && !PerformanceIdleTime && State == PowerDeviceD3;
    return NULL;
}

/* The top of the parent's stack answers for the parent */
static NTSTATUS ParentStatus;
static BOOLEAN ParentPends;
static UCHAR ParentMinor;
static DEVICE_CAPABILITIES ParentCapabilities, AskedCapabilities;
static PIRP PendingIrp;
static VOID AnswerParent(PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    if (Stack->MinorFunction == IRP_MN_QUERY_CAPABILITIES)
    {
        AskedCapabilities = *Stack->Parameters.DeviceCapabilities.Capabilities;
        *Stack->Parameters.DeviceCapabilities.Capabilities = ParentCapabilities;
    }
    Irp->IoStatus.Status = ParentStatus;
    IofCompleteRequest(Irp, IO_NO_INCREMENT);
}
static NTSTATUS NTAPI DispatchParent(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    HOST_CHECK(DeviceObject == &Filter && Irp->IoStatus.Status == STATUS_NOT_SUPPORTED);
    ParentMinor = IoGetCurrentIrpStackLocation(Irp)->MinorFunction;
    if (ParentPends)
    {
        IoMarkIrpPending(Irp);
        PendingIrp = Irp;
        return STATUS_PENDING;
    }
    AnswerParent(Irp);
    return ParentStatus;
}
NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PIRP Irp = PendingIrp;

    HOST_CHECK(Irp != NULL && !Alertable && !Timeout);
    PendingIrp = NULL;
    AnswerParent(Irp);
    HOST_CHECK_MSG(((PKEVENT)Object)->Header.SignalState, "the end of a request that was pending is not reported");
    return STATUS_SUCCESS;
}

static VOID SetUp(ULONG PortFlags, ULONG Depth, ULONG Alignment)
{
    memset(&Channel, 0, sizeof(Channel));
    memset(&Fdo, 0, sizeof(Fdo));
    memset(&Filter, 0, sizeof(Filter));
    Driver.MajorFunction[IRP_MJ_PNP] = DispatchParent;
    Fdo.DriverObject = Filter.DriverObject = &Driver;
    Fdo.DeviceExtension = &Channel;
    Fdo.AlignmentRequirement = Alignment;
    Fdo.AttachedDevice = &Filter;
    Filter.StackSize = 2;
    Channel.Common.Flags = DO_IS_FDO;
    Channel.Common.Self = &Fdo;
    Channel.DeviceObjectNumber = 7;
    Channel.PortData.PortFlags = PortFlags;
    Channel.PortData.PortNumber = PORT;
    Channel.PortData.QueueDepth = Depth;
    Channel.PortData.LocalBuffer = &Channel;
    ParentStatus = STATUS_SUCCESS;
    ParentPends = FALSE;
}
static BOOLEAN Create(ULONG TargetId, ULONG Lun)
{
    Disk = AtaPdoCreateDevice(&Channel, AtaMarshallScsiAddress(PORT, TargetId, Lun));
    Pdo = Disk ? Disk->Common.Self : NULL;
    return Disk != NULL;
}
static VOID Name(PCSTR Friendly, PCSTR Revision, UCHAR DeviceType)
{
    memset(Disk->FriendlyName, 0, sizeof(Disk->FriendlyName));
    memset(Disk->RevisionNumber, 0, sizeof(Disk->RevisionNumber));
    memcpy(Disk->FriendlyName, Friendly, strlen(Friendly));
    memcpy(Disk->RevisionNumber, Revision, strlen(Revision));
    Disk->InquiryData.DeviceType = DeviceType;
}

/* Sends a request whose stack location is prepared, and returns what it leaves. The status it has before is STATUS_NOT_SUPPORTED */
static IO_STACK_LOCATION Parameters;
static IO_STATUS_BLOCK Ask(UCHAR Minor)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    IO_STATUS_BLOCK Result;
    NTSTATUS Status;

    IoSetNextIrpStackLocation(Irp);
    *IoGetCurrentIrpStackLocation(Irp) = Parameters;
    IoGetCurrentIrpStackLocation(Irp)->MajorFunction = IRP_MJ_PNP;
    IoGetCurrentIrpStackLocation(Irp)->MinorFunction = Minor;
    IoGetCurrentIrpStackLocation(Irp)->Control = 0;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp->IoStatus.Information = 0;
    Status = AtaDispatchPnp(Pdo, Irp);
    Result = Irp->IoStatus;
    HOST_CHECK_MSG(Status == Result.Status && Irp->CurrentLocation == Irp->StackCount + 1, "request %x returns %x, and ends with %x", Minor, Status, Result.Status);
    HOST_CHECK_MSG(Disk->Common.RemoveLock.Common.IoCount == 1, "request %x keeps the device", Minor);
    IoFreeIrp(Irp);
    memset(&Parameters, 0, sizeof(Parameters));
    return Result;
}

/* CREATION ********************************************************************/

static VOID TestCreate(VOID)
{
    static const struct { ULONG PortFlags, Target, Lun; UCHAR Select; ULONG DeviceFlags; } Places[] =
    {
        { 0, 0, 0, 0xA0, 0 },
        { 0, 1, 0, 0xB0, 0 },
        { 0, 2, 0, 0xA0, 0 },
        { 0, 3, 5, 0xB5, 0 },
        { PORT_FLAG_IS_AHCI, 0, 0, 0xA0, 0 },
        { PORT_FLAG_IS_AHCI, 1, 0, 0xA0, 0 },
        { PORT_FLAG_IS_AHCI | PORT_FLAG_IS_EXTERNAL, 15, 7, 0xA7, DEVICE_IS_PDO_REMOVABLE },
        { PORT_FLAG_PIO_VIA_DMA, 0, 0, 0xA0, DEVICE_PIO_VIA_DMA },
        { PORT_FLAG_PIO_FOR_LBA48_XFER, 0, 0, 0xA0, DEVICE_PIO_FOR_LBA48_XFER },
    };
    static const ULONG Depths[] = { 1, 4, 31, 32 };
    ULONG i, j, Depth;

    for (i = 0; i < RTL_NUMBER_OF(Places); i++)
    {
        WCHAR Expected[80];

        Depth = Depths[i % 4];
        SetUp(Places[i].PortFlags, Depth, i % 2 ? FILE_LONG_ALIGNMENT : 0);
        Channel.Common.Flags |= 0x100;
        HOST_CHECK(Create(Places[i].Target, Places[i].Lun));

        _snwprintf(Expected, 80, L"\\Device\\Ide\\IdeDeviceP7T%luL%lu-%lx", Places[i].Target, Places[i].Lun, i);
        HOST_CHECK_MSG(!wcscmp(LastName, Expected), "device %u has another name", i);
        HOST_CHECK(LastType == FILE_DEVICE_MASS_STORAGE && LastCharacteristics == FILE_DEVICE_SECURE_OPEN && LastSize == sizeof(*Disk));
        HOST_CHECK(Pdo->Flags == (DO_DEVICE_INITIALIZING | DO_DIRECT_IO));
        HOST_CHECK(Pdo->AlignmentRequirement == max(ATA_MIN_BUFFER_ALIGNMENT, Fdo.AlignmentRequirement));

        HOST_CHECK(Pdo->DeviceExtension == Disk && Disk->Common.Flags == 0x100 && Disk->Common.FdoExt == &Channel);
        HOST_CHECK(Disk->Common.DevicePowerState == PowerDeviceD0 && Disk->Common.SystemPowerState == PowerSystemWorking);
        HOST_CHECK(Disk->Common.RemoveLock.Common.IoCount == 1 && Disk->TransferModeAllowedMask == MAXULONG);
        HOST_CHECK(Disk->Device.AtaScsiAddress.AsULONG == AtaMarshallScsiAddress(PORT, Places[i].Target, Places[i].Lun).AsULONG);
        HOST_CHECK(Disk->Device.TransportFlags == Places[i].Target && Disk->Device.DeviceSelect == Places[i].Select);
        HOST_CHECK(Disk->Device.DeviceFlags == (DEVICE_UNINITIALIZED | DEVICE_PIO_ONLY | Places[i].DeviceFlags));
        HOST_CHECK(Disk->Device.SectorSize == ATA_MIN_SECTOR_SIZE && Disk->Device.PortData == &Channel.PortData && Disk->Device.LocalBuffer == &Channel);
        HOST_CHECK(!Disk->Device.QueueFlags && !Disk->Device.PowerIdleCounter && !Disk->GtfDataBuffer && !Disk->DeviceClaimed && !Disk->ReportedMissing);

        HOST_CHECK(Disk->Device.MaxRequestsBitmap == (Depth == 32 ? MAXULONG : (1u << Depth) - 1) && Disk->Device.FreeRequestsBitmap == Disk->Device.MaxRequestsBitmap);
        for (j = 0; j < Depth; j++)
            HOST_CHECK(Disk->Device.Requests[j].Device == (PVOID)&Disk->Device && Disk->Device.Requests[j].Signature == ATA_DEVICE_REQUEST_SIGNATURE && !Disk->Device.Requests[j].Srb);
        HOST_CHECK(IsListEmpty(&Disk->Device.DeviceQueueList) && IsListEmpty(&Disk->PowerIrpQueueList));
        HOST_CHECK(!KeReadStateEvent(&Disk->Device.QueueStoppedEvent) && !KeReadStateEvent(&Disk->Worker.EnumerationEvent) && !KeReadStateEvent(&Disk->Worker.ConfigureEvent));

        Deletes = IdleEnds = 0;
        if (i & 1)
            Disk->GtfDataBuffer = ExAllocatePoolWithTag(PagedPool, 7, ATAPORT_TAG);
        if (i & 2)
            Disk->Device.PowerIdleCounter = &Depth;
        AtaPdoFreeDevice(Disk);
        HOST_CHECK(Deletes == 1 && IdleEnds == !!(i & 2) && HostPoolAllocations == HostPoolFrees);
    }
}

static VOID TestCreateFails(VOID)
{
    SetUp(0, 32, 0);
    Deletes = 0;
    ObjectFails = TRUE;
    HOST_CHECK(!Create(0, 0) && !Deletes && HostPoolAllocations == HostPoolFrees);
    ObjectFails = FALSE;
    HostPoolFailAfter = 0;
    HOST_CHECK(!Create(0, 0) && Deletes == 1 && HostPoolFailAfter == -1 && HostPoolAllocations == HostPoolFrees);
}

/* IDENTIFIERS *****************************************************************/

/* The texts of a list are separated by '|' here */
static VOID ExpectText(int Line, IO_STATUS_BLOCK Result, PCSTR Expected, BOOLEAN IsList)
{
    PWCHAR Text = (PWCHAR)Result.Information;
    char Found[512];
    ULONG i;

    HOST_CHECK_MSG(Result.Status == STATUS_SUCCESS && Text, "line %d: status %x", Line, Result.Status);
    if (Result.Status != STATUS_SUCCESS || !Text)
        return;
    for (i = 0; i < sizeof(Found) - 1 && (Text[i] || (IsList && Text[i + 1])); i++)
        Found[i] = Text[i] ? (char)Text[i] : '|';
    Found[i] = 0;
    HOST_CHECK_MSG(!strcmp(Found, Expected), "line %d: \"%s\", expected \"%s\"", Line, Found, Expected);
    ExFreePool(Text);
}
static IO_STATUS_BLOCK QueryId(ULONG Type)
{
    Parameters.Parameters.QueryId.IdType = Type;
    return Ask(IRP_MN_QUERY_ID);
}
static IO_STATUS_BLOCK QueryText(ULONG Type)
{
    Parameters.Parameters.QueryDeviceText.DeviceTextType = Type;
    return Ask(IRP_MN_QUERY_DEVICE_TEXT);
}
#define ID(Type, Text) ExpectText(__LINE__, QueryId(Type), Text, FALSE)
#define IDS(Type, Text) ExpectText(__LINE__, QueryId(Type), Text, TRUE)
#define TEXT_OF(Type, Text) ExpectText(__LINE__, QueryText(Type), Text, FALSE)

static VOID TestIds(VOID)
{
    static const PCSTR Types[][2] =
    {
        { "Disk", "GenDisk" }, { "Sequential", "GenSequential" }, { "Printer", "GenPrinter" }, { "Processor", "GenProcessor" }, { "Worm", "GenWorm" },
        { "CdRom", "GenCdRom" }, { "Scanner", "GenScanner" }, { "Optical", "GenOptical" }, { "Changer", "GenChanger" }, { "Net", "GenNet" }, { "Other", "IdeOther" },
    };
    char Expected[512];
    ULONG i;

    SetUp(0, 1, 0);
    HOST_CHECK(Create(1, 3));

    Name("VBOX CD-ROM", "1.0", READ_ONLY_DIRECT_ACCESS_DEVICE);
    ID(BusQueryDeviceID, "IDE\\CdRomVBOX_CD-ROM_____________________________1.0_____");
    IDS(BusQueryHardwareIDs, "IDE\\CdRomVBOX_CD-ROM_____________________________1.0_____|IDE\\VBOX_CD-ROM_____________________________1.0_____|"
                             "IDE\\CdRomVBOX_CD-ROM_____________________________|VBOX_CD-ROM_____________________________1.0_____|GenCdRom");
    IDS(BusQueryCompatibleIDs, "GenCdRom");
    ID(BusQueryInstanceID, "2.1.3");
    TEXT_OF(DeviceTextDescription, "VBOX CD-ROM");
    TEXT_OF(DeviceTextLocationInformation, "Channel 2, Target 1, Lun 3");

    for (i = 0; i < 0x20; i++)
    {
        PCSTR const *Type = Types[min(i, RTL_NUMBER_OF(Types) - 1)];

        Name("A", "B", (UCHAR)i);
        snprintf(Expected, sizeof(Expected), "IDE\\%sA_______________________________________B_______", Type[0]);
        ID(BusQueryDeviceID, Expected);
        snprintf(Expected, sizeof(Expected), "IDE\\%sA_______________________________________B_______|IDE\\A_______________________________________B_______|"
                 "IDE\\%sA_______________________________________|A_______________________________________B_______|%s", Type[0], Type[0], Type[1]);
        IDS(BusQueryHardwareIDs, Expected);
        IDS(BusQueryCompatibleIDs, Type[1]);
    }

    /* The longest texts there are, and characters that no identifier may have */
    Name("0123456789012345678901234567890123456789", "ABCDEFGH", SEQUENTIAL_ACCESS_DEVICE);
    ID(BusQueryDeviceID, "IDE\\Sequential0123456789012345678901234567890123456789ABCDEFGH");
    IDS(BusQueryHardwareIDs, "IDE\\Sequential0123456789012345678901234567890123456789ABCDEFGH|IDE\\0123456789012345678901234567890123456789ABCDEFGH|"
                             "IDE\\Sequential0123456789012345678901234567890123456789|0123456789012345678901234567890123456789ABCDEFGH|GenSequential");
    TEXT_OF(DeviceTextDescription, "0123456789012345678901234567890123456789");
    Name("a,b c\177d\200e%s", "%x\t", DIRECT_ACCESS_DEVICE);
    ID(BusQueryDeviceID, "IDE\\Diska_b_c_d_e%s_____________________________%x______");
    Name("", "", DIRECT_ACCESS_DEVICE);
    ID(BusQueryDeviceID, "IDE\\Disk________________________________________________");
    TEXT_OF(DeviceTextDescription, "");

    /* A drive for super floppies has a class driver of its own */
    Disk->Device.DeviceFlags |= DEVICE_IS_SUPER_FLOPPY;
    IDS(BusQueryHardwareIDs, "IDE\\Disk________________________________________________|IDE\\________________________________________________|"
                             "IDE\\Disk________________________________________|________________________________________________|GenSFloppy");
    IDS(BusQueryCompatibleIDs, "GenSFloppy");

    Disk->Device.AtaScsiAddress.PathId = 255;
    Disk->Device.AtaScsiAddress.TargetId = 254;
    Disk->Device.AtaScsiAddress.Lun = 253;
    ID(BusQueryInstanceID, "ff.fe.fd");
    TEXT_OF(DeviceTextLocationInformation, "Channel 255, Target 254, Lun 253");

    HOST_CHECK(QueryId(BusQueryDeviceSerialNumber).Status == STATUS_NOT_SUPPORTED);
    HOST_CHECK(QueryId(BusQueryContainerID).Status == STATUS_NOT_SUPPORTED);
    HOST_CHECK(QueryText(2).Status == STATUS_NOT_SUPPORTED && QueryText(MAXULONG).Status == STATUS_NOT_SUPPORTED);

    AtaPdoFreeDevice(Disk);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
}

/* The IRP of the test itself is the first allocation */
static VOID TestNoMemory(VOID)
{
    static const ULONG Ids[] = { BusQueryDeviceID, BusQueryHardwareIDs, BusQueryCompatibleIDs, BusQueryInstanceID };
    IO_STATUS_BLOCK Result;
    ULONG i;

    SetUp(0, 1, 0);
    HOST_CHECK(Create(0, 0));
    for (i = 0; i < RTL_NUMBER_OF(Ids); i++)
    {
        HostPoolFailAfter = 1;
        Result = QueryId(Ids[i]);
        HOST_CHECK(Result.Status == STATUS_INSUFFICIENT_RESOURCES && !Result.Information && HostPoolFailAfter == -1);
    }
    for (i = DeviceTextDescription; i <= DeviceTextLocationInformation; i++)
    {
        HostPoolFailAfter = 1;
        Result = QueryText(i);
        HOST_CHECK(Result.Status == STATUS_INSUFFICIENT_RESOURCES && !Result.Information && HostPoolFailAfter == -1);
    }
    HostPoolFailAfter = 1;
    Parameters.Parameters.QueryDeviceRelations.Type = TargetDeviceRelation;
    Result = Ask(IRP_MN_QUERY_DEVICE_RELATIONS);
    HOST_CHECK(Result.Status == STATUS_INSUFFICIENT_RESOURCES && !Result.Information && !References && HostPoolFailAfter == -1);

    HostPoolFailAfter = 1;
    Parameters.Parameters.DeviceCapabilities.Capabilities = &AskedCapabilities;
    HOST_CHECK(Ask(IRP_MN_QUERY_CAPABILITIES).Status == STATUS_INSUFFICIENT_RESOURCES && !References && HostPoolFailAfter == -1);

    AtaPdoFreeDevice(Disk);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
}

/* CAPABILITIES AND RELATIONS **************************************************/

static VOID TestCapabilities(VOID)
{
    DEVICE_CAPABILITIES Capabilities, Expected;
    ULONG i;

    for (i = 0; i < 4; i++)
    {
        SetUp(i & 1 ? PORT_FLAG_IS_EXTERNAL : 0, 1, 0);
        HOST_CHECK(Create(3, 2));
        ParentPends = i & 2;
        memset(&ParentCapabilities, 0xFF, sizeof(ParentCapabilities));
        ParentCapabilities.Size = sizeof(ParentCapabilities);
        ParentCapabilities.Version = 1;
        ParentCapabilities.DeviceState[PowerSystemSleeping3] = PowerDeviceD2;
        Expected = ParentCapabilities;
        Expected.UINumber = 3;
        Expected.UniqueID = FALSE;
        Expected.SurpriseRemovalOK = FALSE;
        Expected.Removable = i & 1;
        Expected.D1Latency = Expected.D2Latency = Expected.D3Latency = 310000;
        Expected.Address = 0x23;

        memset(&Capabilities, 0, sizeof(Capabilities));
        Parameters.Parameters.DeviceCapabilities.Capabilities = &Capabilities;
        HOST_CHECK(Ask(IRP_MN_QUERY_CAPABILITIES).Status == STATUS_SUCCESS && ParentMinor == IRP_MN_QUERY_CAPABILITIES);
        HOST_CHECK_MSG(!memcmp(&Capabilities, &Expected, sizeof(Expected)), "case %u: the capabilities differ", i);
        HOST_CHECK(AskedCapabilities.Size == sizeof(Capabilities) && AskedCapabilities.Version == 1 && AskedCapabilities.Address == MAXULONG);
        HOST_CHECK(AskedCapabilities.UINumber == MAXULONG && !AskedCapabilities.Removable && !AskedCapabilities.D3Latency);

        /* Without an answer of the parent nothing is changed */
        ParentStatus = STATUS_DEVICE_NOT_READY;
        memset(&Capabilities, 0x5A, sizeof(Capabilities));
        Expected = Capabilities;
        Parameters.Parameters.DeviceCapabilities.Capabilities = &Capabilities;
        HOST_CHECK(Ask(IRP_MN_QUERY_CAPABILITIES).Status == STATUS_DEVICE_NOT_READY && !memcmp(&Capabilities, &Expected, sizeof(Expected)));
        AtaPdoFreeDevice(Disk);
        HOST_CHECK(!References && HostPoolAllocations == HostPoolFrees);
    }
}

static VOID TestOtherRequests(VOID)
{
    static const UCHAR Unknown[] = { IRP_MN_QUERY_INTERFACE, IRP_MN_QUERY_RESOURCES, IRP_MN_QUERY_RESOURCE_REQUIREMENTS, IRP_MN_FILTER_RESOURCE_REQUIREMENTS,
                                     IRP_MN_EJECT, IRP_MN_SET_LOCK, IRP_MN_QUERY_BUS_INFORMATION, 0x0E, 0x7F };
    static const struct { ULONG Type; ULONG Offset; } Usages[] =
    {
        { DeviceUsageTypePaging, FIELD_OFFSET(ATAPORT_COMMON_EXTENSION, PageFiles) },
        { DeviceUsageTypeHibernation, FIELD_OFFSET(ATAPORT_COMMON_EXTENSION, HibernateFiles) },
        { DeviceUsageTypeDumpFile, FIELD_OFFSET(ATAPORT_COMMON_EXTENSION, DumpFiles) },
    };
    PDEVICE_RELATIONS Relations;
    IO_STATUS_BLOCK Result;
    ULONG i;

    SetUp(0, 1, 0);
    HOST_CHECK(Create(0, 0));

    Parameters.Parameters.QueryDeviceRelations.Type = TargetDeviceRelation;
    Result = Ask(IRP_MN_QUERY_DEVICE_RELATIONS);
    Relations = (PDEVICE_RELATIONS)Result.Information;
    HOST_CHECK(Result.Status == STATUS_SUCCESS && Relations && Relations->Count == 1 && Relations->Objects[0] == Pdo && References == 1);
    if (Relations)
        ExFreePool(Relations);
    References = 0;
    for (i = 0; i <= SingleBusRelations + 1; i++)
    {
        if (i == TargetDeviceRelation)
            continue;
        Parameters.Parameters.QueryDeviceRelations.Type = i;
        Result = Ask(IRP_MN_QUERY_DEVICE_RELATIONS);
        HOST_CHECK(Result.Status == STATUS_NOT_SUPPORTED && !Result.Information && !References);
    }
    for (i = 0; i < RTL_NUMBER_OF(Unknown); i++)
    {
        Result = Ask(Unknown[i]);
        HOST_CHECK(Result.Status == STATUS_NOT_SUPPORTED && !Result.Information);
    }

    Result = Ask(IRP_MN_QUERY_PNP_DEVICE_STATE);
    HOST_CHECK(Result.Status == STATUS_SUCCESS && !Result.Information);
    for (i = 0; i < RTL_NUMBER_OF(Usages); i++)
    {
        volatile LONG *Files = (LONG *)((PUCHAR)&Disk->Common + Usages[i].Offset);

        StateChanges = 0;
        Parameters.Parameters.UsageNotification.InPath = TRUE;
        Parameters.Parameters.UsageNotification.Type = Usages[i].Type;
        HOST_CHECK(Ask(IRP_MN_DEVICE_USAGE_NOTIFICATION).Status == STATUS_SUCCESS && ParentMinor == IRP_MN_DEVICE_USAGE_NOTIFICATION && *Files == 1 && StateChanges == 1);
        Result = Ask(IRP_MN_QUERY_PNP_DEVICE_STATE);
        HOST_CHECK(Result.Status == STATUS_SUCCESS && Result.Information == PNP_DEVICE_NOT_DISABLEABLE);
        HOST_CHECK(Ask(IRP_MN_QUERY_REMOVE_DEVICE).Status == STATUS_DEVICE_BUSY && Ask(IRP_MN_QUERY_STOP_DEVICE).Status == STATUS_DEVICE_BUSY);
        Parameters.Parameters.UsageNotification.Type = Usages[i].Type;
        HOST_CHECK(Ask(IRP_MN_DEVICE_USAGE_NOTIFICATION).Status == STATUS_SUCCESS && *Files == 0);
        HOST_CHECK(Ask(IRP_MN_QUERY_REMOVE_DEVICE).Status == STATUS_SUCCESS && Ask(IRP_MN_CANCEL_REMOVE_DEVICE).Status == STATUS_SUCCESS);
        HOST_CHECK(Ask(IRP_MN_QUERY_STOP_DEVICE).Status == STATUS_SUCCESS && Ask(IRP_MN_CANCEL_STOP_DEVICE).Status == STATUS_SUCCESS);
    }

    /* A device that goes takes no request any more */
    Disk->Common.RemoveLock.Common.Removed = TRUE;
    HOST_CHECK(QueryId(BusQueryDeviceID).Status == STATUS_DELETE_PENDING && Ask(IRP_MN_QUERY_REMOVE_DEVICE).Status == STATUS_DELETE_PENDING);

    AtaPdoFreeDevice(Disk);
    HOST_CHECK(!References && HostPoolAllocations == HostPoolFrees);
}

int main(void)
{
    TestCreate();
    TestCreateFails();
    TestIds();
    TestNoMemory();
    TestCapabilities();
    TestOtherRequests();
    return HOST_CHECK_DONE();
}
