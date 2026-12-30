/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The device object of an ATA channel is started, stopped and removed, and keeps the list of its devices
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/atapi.h"
#include "drivers/storage/ide/atapi/channel.h"
#include <hostrt.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define DISKS 3
#define LINKS 16
/* The second name is optional, so its flag is left out */
#define PORT_FLAGS (Port->PortFlags & ~PORT_FLAG_DOS_LINK_CREATED)
#define OWN_FLAGS (PORT_FLAG_SYMLINK_CREATED | PORT_FLAG_IO_TIMER_ACTIVE | PORT_FLAG_CHANNEL_ATTACHED)

DRIVER_INITIALIZE DriverEntry;

/* What the driver holds. All of it has to be given back */
static struct
{
    LONG Buffers, Mappings, Threads, Handles, Names, Enabled, Timers, Attached;
} Held;
static WCHAR Links[LINKS][40], Targets[LINKS][40];
static CONFIGURATION_INFORMATION Configuration;

/* The call that fails: every stand-in that can fail counts */
static ULONG Calls, FailingCall;
static BOOLEAN Fails(VOID) { return ++Calls == FailingCall; }

/* The sources are built with this in the place of _vsnprintf: a text that just fits is no error and has no end mark */
int ChannelPrint(char *Buffer, size_t Count, const char *Format, va_list Arguments)
{
    CHAR Text[512];
    int Length = vsnprintf(Text, sizeof(Text), Format, Arguments);

    HOST_CHECK(Length >= 0 && Length < (int)sizeof(Text));
    memcpy(Buffer, Text, min(Count, (size_t)Length + 1));
    return (size_t)Length > Count ? -1 : Length;
}

static CHAR Log[2048];
static VOID Note(PCSTR Format, ...)
{
    size_t Length = strlen(Log);
    va_list Arguments;

    if (Length)
        Log[Length++] = ' ';
    va_start(Arguments, Format);
    vsnprintf(Log + Length, sizeof(Log) - Length, Format, Arguments);
    va_end(Arguments);
}
static VOID ExpectLog(int Line, PCSTR Expected)
{
    HOST_CHECK_MSG(!strcmp(Log, Expected), "line %d: \"%s\", expected \"%s\"", Line, Log, Expected);
    Log[0] = 0;
}
#define EXPECT(Text) ExpectLog(__LINE__, Text)

/* The objects */
static DRIVER_OBJECT Driver, ParentDriver;
static DRIVER_EXTENSION DriverExtension;
static PDEVICE_OBJECT Parent, Fdo;
static PATAPORT_CHANNEL_EXTENSION Channel;
static PATAPORT_PORT_DATA Port;
static ULONG DevicesDeleted, FdoDeletes;

/* The controller driver below the channel */
static PCIIDEX_CHANNEL_INTERFACE Offer;
static PVOID PortContext;
static PPORT_NOTIFICATION PortNotification;
static PATA_DEVICE_REQUEST *Slots;
static ULONG Queries, Attaches, Detaches;
static NTSTATUS LowerStatus[32];
static ULONG LowerCalls[32];
static NTSTATUS LastStatusBelow;
static BOOLEAN ThreadBusy;
static ULONG WorkAtDetach;

static NTSTATUS NTAPI AttachChannel(PVOID Context, BOOLEAN Attach)
{
    HOST_CHECK(Context == Offer.ChannelContext && KeGetCurrentIrql() == PASSIVE_LEVEL);
    Note(Attach ? "attach" : "detach");
    if (!Attach)
    {
        HOST_CHECK_MSG(!ThreadBusy, "the channel is detached while the port thread uses it");
        HOST_CHECK_MSG(Held.Attached == 1, "the channel is detached and is not attached");
        Detaches++;
        if (WorkAtDetach)
        {
            /* A last interrupt asks the port thread for a reset, and that turns the channel on again */
            WorkAtDetach--;
            ThreadBusy = TRUE;
            Port->InterruptFlags &= ~PORT_INT_FLAG_IS_IO_ACTIVE;
            return STATUS_SUCCESS;
        }
        Held.Attached = 0;
        return STATUS_SUCCESS;
    }
    HOST_CHECK_MSG(Held.Attached == 0, "the channel is attached twice");
    HOST_CHECK(PortContext == Port && PortNotification == AtaPortNotification && Slots == Port->Slots);
    if (Fails())
        return STATUS_IO_DEVICE_ERROR;
    Held.Attached = 1;
    Attaches++;
    return STATUS_SUCCESS;
}
#define CALLBACK(Name, Value) Offer.Name = (PVOID)(ULONG_PTR)(Value)

static VOID MakeOffer(VOID)
{
    memset(&Offer, 0, sizeof(Offer));
    CALLBACK(ChannelContext, 0x1001);
    Offer.AttachChannel = AttachChannel;
    CALLBACK(SetDeviceData, 0x1002);
    CALLBACK(GetInitTaskFile, 0x1003);
    CALLBACK(DowngradeInterfaceSpeed, 0x1004);
    CALLBACK(InterruptObject, 0x1005);
    CALLBACK(AbortChannel, 0x1006);
    CALLBACK(ResetChannel, 0x1007);
    CALLBACK(EnumerateChannel, 0x1008);
    CALLBACK(IdentifyDevice, 0x1009);
    CALLBACK(SetTransferMode, 0x100A);
    CALLBACK(AllocateSlot, 0x100B);
    CALLBACK(PreparePrdTable, 0x100C);
    CALLBACK(PrepareIo, 0x100D);
    CALLBACK(StartIo, 0x100E);
    CALLBACK(DumpPrepare, 0x100F);
    CALLBACK(DumpWrite, 0x1010);
    CALLBACK(DumpFlush, 0x1011);
    CALLBACK(DmaAdapter, 0x1012);
    CALLBACK(ChannelObject, 0x1013);
    Offer.Channel = 2;
    Offer.TransferModeSupported = PIO_ALL | UDMA_ALL;
    Offer.MaximumTransferLength = 0x20000;
    Offer.MaximumPhysicalPages = 33;
    Offer.QueueDepth = 4;
    Offer.MaxTargetId = DISKS;
    Offer.PortContext = &PortContext;
    Offer.PortNotification = &PortNotification;
    Offer.Slots = &Slots;
}

static NTSTATUS NTAPI ParentPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = Irp->IoStatus.Status;

    HOST_CHECK(DeviceObject == Parent);
    if (Stack->MinorFunction == IRP_MN_QUERY_INTERFACE)
    {
        HOST_CHECK(IsEqualGUID(Stack->Parameters.QueryInterface.InterfaceType, &GUID_PCIIDE_INTERFACE_ROS));
        HOST_CHECK(Stack->Parameters.QueryInterface.Size == sizeof(Offer) && Stack->Parameters.QueryInterface.Version == PCIIDEX_INTERFACE_VERSION);
        Note("interface");
        Queries++;
        Status = STATUS_NOT_SUPPORTED;
        if (!Fails())
        {
            memcpy(Stack->Parameters.QueryInterface.Interface, &Offer, sizeof(Offer));
            Status = STATUS_SUCCESS;
        }
    }
    else
    {
        LowerCalls[Stack->MinorFunction]++;
        LastStatusBelow = Status;
        Note("down(%x)", Stack->MinorFunction);
        if (LowerStatus[Stack->MinorFunction] != STATUS_PENDING)
            Status = LowerStatus[Stack->MinorFunction];
    }
    Irp->IoStatus.Status = Status;
    IofCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}
PIRP IoBuildSynchronousFsdRequest(ULONG MajorFunction, PDEVICE_OBJECT DeviceObject, PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset, PKEVENT Event,
                                  PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp;

    if (Fails())
        return NULL;
    Irp = HostAllocateIrp(DeviceObject->StackSize + 1);
    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    IoGetNextIrpStackLocation(Irp)->MajorFunction = MajorFunction;
    return Irp;
}

static NTSTATUS NTAPI Stop(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context) { return STATUS_MORE_PROCESSING_REQUIRED; }
BOOLEAN IoForwardIrpSynchronously(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, Stop, NULL, TRUE, TRUE, TRUE);
    HOST_CHECK(IofCallDriver(DeviceObject, Irp) != STATUS_PENDING);
    return TRUE;
}

/* Memory, names, timer */
PVOID MmAllocateContiguousMemorySpecifyCache(SIZE_T Size, PHYSICAL_ADDRESS Lowest, PHYSICAL_ADDRESS Highest, PHYSICAL_ADDRESS Boundary, MEMORY_CACHING_TYPE Cache)
{
    HOST_CHECK(Size == ATA_LOCAL_BUFFER_SIZE && Lowest.QuadPart == 0 && Highest.QuadPart == 0xFFFFFFFF && Boundary.QuadPart == 0x10000 && Cache == MmNonCached);
    if (Fails())
        return NULL;
    Held.Buffers++;
    return malloc(Size);
}
PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID Address) { return (PHYSICAL_ADDRESS){.QuadPart = (ULONG)(ULONG_PTR)Address}; }
VOID MmFreeContiguousMemorySpecifyCache(PVOID Address, SIZE_T Size, MEMORY_CACHING_TYPE Cache)
{
    HOST_CHECK(Size == ATA_LOCAL_BUFFER_SIZE && Cache == MmNonCached);
    Held.Buffers--;
    free(Address);
}
PVOID MmAllocateMappingAddress(SIZE_T Size, ULONG Tag)
{
    HOST_CHECK(Size == ATA_RESERVED_PAGES * PAGE_SIZE && Tag == ATAPORT_TAG);
    if (Fails())
        return NULL;
    Held.Mappings++;
    return (PVOID)0x5000;
}
VOID MmFreeMappingAddress(PVOID Address, ULONG Tag)
{
    HOST_CHECK(Address == (PVOID)0x5000 && Tag == ATAPORT_TAG);
    Held.Mappings--;
}
PCONFIGURATION_INFORMATION IoGetConfigurationInformation(VOID) { return &Configuration; }

static ULONG FindLink(PUNICODE_STRING Name)
{
    ULONG i;

    for (i = 0; i < LINKS; i++)
    {
        UNICODE_STRING Link;

        RtlInitUnicodeString(&Link, Links[i]);
        if (Link.Length == Name->Length && !memcmp(Link.Buffer, Name->Buffer, Name->Length))
            break;
    }
    return i;
}
static ULONG CountLinks(VOID)
{
    ULONG i, Count = 0;

    for (i = 0; i < LINKS; i++)
        Count += Links[i][0] != 0;
    return Count;
}
NTSTATUS IoCreateSymbolicLink(PUNICODE_STRING Name, PUNICODE_STRING Target)
{
    ULONG i;

    if (Fails())
        return STATUS_INSUFFICIENT_RESOURCES;
    if (FindLink(Name) < LINKS)
        return STATUS_OBJECT_NAME_COLLISION;
    for (i = 0; Links[i][0]; i++)
        ;
    memcpy(Links[i], Name->Buffer, Name->Length + sizeof(WCHAR));
    memcpy(Targets[i], Target->Buffer, Target->Length + sizeof(WCHAR));
    return STATUS_SUCCESS;
}
NTSTATUS IoDeleteSymbolicLink(PUNICODE_STRING Name)
{
    ULONG i = FindLink(Name);

    if (i == LINKS)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    Links[i][0] = 0;
    return STATUS_SUCCESS;
}
static BOOLEAN HasLink(PCWSTR Name, PCWSTR Target)
{
    UNICODE_STRING String;
    ULONG i;

    RtlInitUnicodeString(&String, Name);
    i = FindLink(&String);
    return i < LINKS && !wcscmp(Targets[i], Target);
}

NTSTATUS IoRegisterDeviceInterface(PDEVICE_OBJECT DeviceObject, CONST GUID *Class, PUNICODE_STRING Reference, PUNICODE_STRING Name)
{
    HOST_CHECK(DeviceObject == Parent && IsEqualGUID(Class, &GUID_DEVINTERFACE_STORAGEPORT) && !Reference);
    if (Fails())
        return STATUS_OBJECT_NAME_NOT_FOUND;
    Held.Names++;
    Name->Buffer = malloc(16);
    Name->Length = 14;
    Name->MaximumLength = 16;
    return STATUS_SUCCESS;
}
VOID RtlFreeUnicodeString(PUNICODE_STRING String)
{
    if (!String->Buffer)
        return;
    Held.Names--;
    free(String->Buffer);
    memset(String, 0, sizeof(*String));
}
NTSTATUS IoSetDeviceInterfaceState(PUNICODE_STRING Name, BOOLEAN Enable)
{
    HOST_CHECK(Name->Buffer != NULL);
    if (Enable && Fails())
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (Held.Enabled == Enable)
        return Enable ? STATUS_OBJECT_NAME_EXISTS : STATUS_OBJECT_NAME_NOT_FOUND;
    Held.Enabled = Enable;
    return STATUS_SUCCESS;
}
static BOOLEAN TimerRuns;
static ULONG TimersMade;
NTSTATUS IoInitializeTimer(PDEVICE_OBJECT DeviceObject, PIO_TIMER_ROUTINE Routine, PVOID Context)
{
    HOST_CHECK(DeviceObject == Fdo && Routine == AtaPortIoTimer && Context == Port);
    HOST_CHECK_MSG(!TimerRuns, "the timer is set up while it runs");
    if (Fails())
        return STATUS_INSUFFICIENT_RESOURCES;
    TimersMade++;
    return STATUS_SUCCESS;
}
VOID IoStartTimer(PDEVICE_OBJECT DeviceObject)
{
    HOST_CHECK(DeviceObject == Fdo && TimersMade);
    TimerRuns = TRUE;
}
VOID IoStopTimer(PDEVICE_OBJECT DeviceObject)
{
    HOST_CHECK(DeviceObject == Fdo && TimerRuns);
    TimerRuns = FALSE;
}

/* The port thread. It ends when it is told to, and gives the channel back before that */
static PKSTART_ROUTINE ThreadRoutine;
static BOOLEAN Signalled;
static ULONG ThreadsMade;
static DISPATCHER_HEADER ThreadObject;
#define THREAD_HANDLE ((HANDLE)(ULONG_PTR)0x44)

VOID NTAPI AtaPortWorkerThread(PVOID Context) { }
NTSTATUS PsCreateSystemThread(PHANDLE Handle, ULONG Access, POBJECT_ATTRIBUTES Attributes, HANDLE Process, PCLIENT_ID ClientId, PKSTART_ROUTINE Routine, PVOID Context)
{
    HOST_CHECK(Routine == AtaPortWorkerThread && Context == Port && (Attributes->Attributes & OBJ_KERNEL_HANDLE));
    HOST_CHECK_MSG(!Held.Threads, "a second port thread is made");
    HOST_CHECK(Port->Worker.InternalRequest.Complete == AtaPortCompleteInternalRequest && IsListEmpty(&Port->PortQueueList));
    if (Fails())
        return STATUS_INSUFFICIENT_RESOURCES;
    ThreadRoutine = Routine;
    Held.Threads++;
    Held.Handles++;
    ThreadsMade++;
    *Handle = THREAD_HANDLE;
    return STATUS_SUCCESS;
}
NTSTATUS ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    HOST_CHECK(Handle == THREAD_HANDLE && Mode == KernelMode);
    *Object = NULL;
    if (Fails())
        return STATUS_INSUFFICIENT_RESOURCES;
    ObfReferenceObject(&ThreadObject);
    *Object = &ThreadObject;
    return STATUS_SUCCESS;
}
VOID AtaPortSignalWorkerThread(PATAPORT_PORT_DATA PortData) { Signalled = TRUE; }

static VOID ThreadEnds(VOID)
{
    if (!Held.Threads)
        return;
    if (!Signalled || !(Port->PortFlags & PORT_FLAG_EXIT_THREAD))
        HostFail("the wait for the port thread never ends");
    ThreadBusy = FALSE;
    if ((Port->PortFlags & PORT_FLAG_CHANNEL_ATTACHED) && Port->AttachChannel)
    {
        Port->AttachChannel(Port->ChannelContext, FALSE);
        Port->AttachChannel = NULL;
    }
    Note("end");
    Held.Threads--;
}
static POBJECT_TYPE ThreadType;
POBJECT_TYPE *PsThreadType = &ThreadType;
NTSTATUS ZwWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Handle == THREAD_HANDLE && !Timeout);
    ThreadEnds();
    return STATUS_SUCCESS;
}
NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    if (Object == &ThreadObject)
    {
        ThreadEnds();
        return STATUS_SUCCESS;
    }
    if (Header->SignalState <= 0)
        HostFail("the wait never ends (%s)", Log);
    return STATUS_SUCCESS;
}
static ULONG Delays;
NTSTATUS KeDelayExecutionThread(KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    HOST_CHECK(Interval->QuadPart < 0);
    if (++Delays % 3 == 0)
    {
        ThreadBusy = FALSE;
        Port->InterruptFlags |= PORT_INT_FLAG_IS_IO_ACTIVE;
    }
    HOST_CHECK_MSG(Delays < 100, "the wait for the port never ends");
    return STATUS_SUCCESS;
}

/* The registry */
static ULONG MaxTargetId, ValuesSet;
NTSTATUS IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG Type, ACCESS_MASK Access, PHANDLE Key)
{
    HOST_CHECK(DeviceObject == Parent && Type == PLUGPLAY_REGKEY_DEVICE);
    Held.Handles++;
    *Key = (HANDLE)0x48;
    return STATUS_SUCCESS;
}
NTSTATUS ZwCreateKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG Index, PUNICODE_STRING Class, ULONG Options, PULONG Disposition)
{
    Held.Handles++;
    *Key = (HANDLE)0x4C;
    return STATUS_SUCCESS;
}
NTSTATUS ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes) { return STATUS_OBJECT_NAME_NOT_FOUND; }
NTSTATUS ZwCreateDirectoryObject(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes) { return STATUS_OBJECT_NAME_COLLISION; }
NTSTATUS ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Buffer, ULONG Length, PULONG Result)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}
NTSTATUS ZwSetValueKey(HANDLE Key, PUNICODE_STRING Name, ULONG Index, ULONG Type, PVOID Data, ULONG Size)
{
    HOST_CHECK(Type == REG_DWORD && Size == sizeof(ULONG));
    if (!wcscmp(Name->Buffer, DD_ATA_REG_MAX_TARGET_ID))
        MaxTargetId = *(PULONG)Data;
    ValuesSet++;
    return STATUS_SUCCESS;
}
NTSTATUS ZwClose(HANDLE Handle)
{
    Held.Handles--;
    return STATUS_SUCCESS;
}

/* The scan. A disk of the test is there, or it is not, or it is another one than before */
static ATA_DEVICE_STATUS DiskStatus[DISKS];
static ULONG Scans, TimingRequests;
VOID AtaDeviceQueueEvent(PATAPORT_PORT_DATA PortData, PATAPORT_DEVICE_EXTENSION DevExt, ATA_PORT_ACTION Action)
{
    ULONG Target;

    if (Action == ACTION_PORT_TIMING)
    {
        TimingRequests++;
        return;
    }
    if (!Held.Threads)
        return;
    if (Action == ACTION_ENUM_PORT)
    {
        Scans++;
        Port->Worker.DeviceCount = DISKS;
        KeSetEvent(&Port->Worker.EnumerationEvent, IO_NO_INCREMENT, FALSE);
        return;
    }
    if (!DevExt)
        return;
    Target = DevExt->Device.AtaScsiAddress.TargetId;
    DevExt->Worker.EnumStatus = DiskStatus[Target];
    if (Action == ACTION_ENUM_DEVICE_NEW && DiskStatus[Target] != DEV_STATUS_NO_DEVICE)
    {
        DevExt->Worker.EnumStatus = DEV_STATUS_NEW_DEVICE;
        DiskStatus[Target] = DEV_STATUS_SAME_DEVICE;
        DevExt->DeviceType = DEV_ATA;
        DevExt->IdentifyDeviceData.NumCylinders = 100;
        DevExt->IdentifyDeviceData.NumHeads = 16;
        DevExt->IdentifyDeviceData.NumSectorsPerTrack = 63;
    }
    else if (DiskStatus[Target] == DEV_STATUS_NEW_DEVICE)
    {
        DevExt->RemovalPending = TRUE;
    }
    KeSetEvent(&DevExt->Worker.EnumerationEvent, IO_NO_INCREMENT, FALSE);
    KeSetEvent(&DevExt->Worker.ConfigureEvent, IO_NO_INCREMENT, FALSE);
}

/* The rest of the driver has no part in this */
VOID NTAPI AtaPortWorkerSignalDpc(PKDPC Dpc, PVOID Context, PVOID Argument1, PVOID Argument2) { }
VOID NTAPI AtaPortIoTimer(PDEVICE_OBJECT DeviceObject, PVOID Context) { }
VOID AtaPortNotification(PORT_NOTIFICATION_TYPE Type, PVOID Context, ...) { }
ATA_COMPLETION_ACTION AtaPortCompleteInternalRequest(PATA_DEVICE_REQUEST Request) { return COMPLETE_NO_IRP; }
VOID NTAPI AtaReqCompletionDpc(PKDPC Dpc, PVOID Context, PVOID Argument1, PVOID Argument2) { }
SLIST_HEADER AtapCompletionQueueList;
KDPC AtapCompletionDpc;
NTSTATUS NTAPI AtaDispatchScsi(PDEVICE_OBJECT DeviceObject, PIRP Irp) { return STATUS_NOT_SUPPORTED; }
NTSTATUS NTAPI AtaDispatchPower(PDEVICE_OBJECT DeviceObject, PIRP Irp) { return STATUS_NOT_SUPPORTED; }
NTSTATUS NTAPI AtaDispatchWmi(PDEVICE_OBJECT DeviceObject, PIRP Irp) { return STATUS_NOT_SUPPORTED; }
NTSTATUS NTAPI AtaDispatchDeviceControl(PDEVICE_OBJECT DeviceObject, PIRP Irp) { return STATUS_NOT_SUPPORTED; }
VOID AtaReqFreezeQueue(PATAPORT_DEVICE_EXTENSION DevExt, ULONG Flags) { DevExt->Device.QueueFlags |= Flags; }
VOID AtaReqThawQueue(PATAPORT_DEVICE_EXTENSION DevExt, ULONG Flags) { DevExt->Device.QueueFlags &= ~Flags; }
VOID AtaReqWaitForOutstandingIoToComplete(PATAPORT_IO_CONTEXT Device, PSCSI_REQUEST_BLOCK Srb) { }
VOID AtaReqFlushDeviceQueue(PATAPORT_IO_CONTEXT Device) { }
VOID AtaCreateStandardInquiryData(PATAPORT_DEVICE_EXTENSION DevExt) { }
NTSTATUS AtaPdoWmiRegistration(PATAPORT_DEVICE_EXTENSION DevExt, BOOLEAN Register) { return STATUS_SUCCESS; }
PULONG PoRegisterDeviceForIdleDetection(PDEVICE_OBJECT DeviceObject, ULONG ConservationIdleTime, ULONG PerformanceIdleTime, DEVICE_POWER_STATE State) { return NULL; }
VOID IoInvalidateDeviceState(PDEVICE_OBJECT DeviceObject) { }

/* Deleted memory is not given back to the allocator, so that a use of it is seen */
static BOOLEAN PortGoes;
static PDEVICE_OBJECT DeletedDevices[16];
static LONG DeletedLocks[16];
VOID IoDeleteDevice(PDEVICE_OBJECT DeviceObject)
{
    PATAPORT_COMMON_EXTENSION Common = DeviceObject->DeviceExtension;

    HOST_CHECK_MSG(!PortGoes || !Held.Threads, "a device is deleted while the port thread runs");
    DeletedLocks[DevicesDeleted + FdoDeletes] = Common->RemoveLock.Common.Removed ? 0 : 1 + Common->RemoveLock.Common.IoCount;
    DeletedDevices[DevicesDeleted + FdoDeletes] = DeviceObject;
    if (DeviceObject == Fdo)
    {
        HOST_CHECK_MSG(!Parent->AttachedDevice, "the channel is deleted while it is attached");
        FdoDeletes++;
    }
    else
    {
        DevicesDeleted++;
    }
    memset(DeviceObject->DeviceExtension, 0xDD, DeviceObject->Size - sizeof(*DeviceObject));
}

/* Requests of the PnP manager */
static PIRP Irp;
static NTSTATUS PnpWith(UCHAR Minor, PIO_STACK_LOCATION Parameters, ULONG_PTR Information)
{
    PIO_STACK_LOCATION Stack;
    ULONG Before = HostCompletedIrps;
    NTSTATUS Status;

    Irp = HostAllocateIrp(4);
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp->IoStatus.Information = Information;
    Stack = IoGetNextIrpStackLocation(Irp);
    if (Parameters)
        *Stack = *Parameters;
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = Minor;
    Status = IofCallDriver(Fdo, Irp);
    HOST_CHECK_MSG(HostCompletedIrps > Before && Irp->CurrentLocation == Irp->StackCount + 1, "request %x is not completed", Minor);
    HOST_CHECK_MSG(Status == Irp->IoStatus.Status, "request %x returns %x and ends with %x", Minor, Status, Irp->IoStatus.Status);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    return Status;
}
static NTSTATUS Pnp(UCHAR Minor) { return PnpWith(Minor, NULL, 0); }

static VOID World(VOID)
{
    UNICODE_STRING RegistryPath;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(LowerStatus); i++)
        LowerStatus[i] = STATUS_PENDING;
    for (i = 0; i < 0x18; i++)
        LowerStatus[i] = i == IRP_MN_START_DEVICE || i == IRP_MN_STOP_DEVICE || i == IRP_MN_DEVICE_USAGE_NOTIFICATION ? STATUS_SUCCESS : STATUS_PENDING;
    for (i = 0; i < DISKS; i++)
        DiskStatus[i] = DEV_STATUS_SAME_DEVICE;
    PortGoes = FALSE;
    MakeOffer();
    Driver.DriverExtension = &DriverExtension;
    RtlInitUnicodeString(&RegistryPath, L"\\Registry\\Atapi");
    HOST_CHECK(DriverEntry(&Driver, &RegistryPath) == STATUS_SUCCESS);
    ParentDriver.MajorFunction[IRP_MJ_PNP] = ParentPnp;
    HOST_CHECK(IoCreateDevice(&ParentDriver, 16, NULL, FILE_DEVICE_CONTROLLER, 0, FALSE, &Parent) == STATUS_SUCCESS);
    HOST_CHECK(DriverExtension.AddDevice(&Driver, Parent) == STATUS_SUCCESS);
    Fdo = Parent->AttachedDevice;
    Channel = Fdo->DeviceExtension;
    Port = &Channel->PortData;
    Held.Handles = 0;
    Log[0] = 0;
}

static VOID ExpectNothingHeld(int Line, PCSTR What)
{
    HOST_CHECK_MSG(!Held.Buffers && !Held.Mappings && !Held.Threads && !Held.Handles && !Held.Names && !Held.Enabled && !TimerRuns && !Held.Attached,
                   "line %d: %s: %d buffers, %d mappings, %d threads, %d handles, %d names, enabled %d, timer %d, attached %d are left", Line, What, Held.Buffers,
                   Held.Mappings, Held.Threads, Held.Handles, Held.Names, Held.Enabled, TimerRuns, Held.Attached);
    HOST_CHECK_MSG(!HostObjectReferences, "line %d: %s: %d object references are left", Line, What, HostObjectReferences);
    HOST_CHECK_MSG(!CountLinks() && !Configuration.ScsiPortCount, "line %d: %s: %u links and %u SCSI ports are left", Line, What, CountLinks(),
                   Configuration.ScsiPortCount);
}
#define NOTHING_HELD(What) ExpectNothingHeld(__LINE__, What)

static VOID ExpectRunning(int Line)
{
    HOST_CHECK_MSG(Held.Buffers == 1 && Held.Mappings == 1 && Held.Threads == 1 && Held.Handles == 0 && Held.Names == 1 && Held.Enabled == 1 && TimerRuns && Held.Attached,
                   "line %d: %d buffers, %d mappings, %d threads, %d handles, %d names, enabled %d, timer %d, attached %d", Line, Held.Buffers, Held.Mappings,
                   Held.Threads, Held.Handles, Held.Names, Held.Enabled, TimerRuns, Held.Attached);
    HOST_CHECK_MSG(CountLinks() == 2 && Configuration.ScsiPortCount == 1, "line %d: %u links, %u ports", Line, CountLinks(), Configuration.ScsiPortCount);
}
#define RUNNING() ExpectRunning(__LINE__)

static VOID Start(VOID)
{
    HOST_CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS);
    RUNNING();
    Log[0] = 0;
}
static VOID Remove(VOID)
{
    PortGoes = TRUE;
    HOST_CHECK(Pnp(IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(FdoDeletes == 1 && LowerCalls[IRP_MN_REMOVE_DEVICE] == 1 && LastStatusBelow == STATUS_SUCCESS);
}

/* START **********************************************************************/

static VOID TestStart(VOID)
{
    PSCATTER_GATHER_LIST List;

    World();
    HOST_CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS);
    RUNNING();
    EXPECT("down(0) interface attach");
    HOST_CHECK(Attaches == 1 && Queries == 1 && ThreadsMade == 1 && LowerCalls[IRP_MN_START_DEVICE] == 1);

#define TAKEN(Name) HOST_CHECK_MSG((ULONG_PTR)Port->Name == (ULONG_PTR)Offer.Name, "%s is not taken", #Name)
    TAKEN(ChannelContext);
    TAKEN(AttachChannel);
    TAKEN(SetDeviceData);
    TAKEN(GetInitTaskFile);
    TAKEN(DowngradeInterfaceSpeed);
    TAKEN(InterruptObject);
    TAKEN(AbortChannel);
    TAKEN(ResetChannel);
    TAKEN(EnumerateChannel);
    TAKEN(IdentifyDevice);
    TAKEN(SetTransferMode);
    TAKEN(AllocateSlot);
    TAKEN(PreparePrdTable);
    TAKEN(PrepareIo);
    TAKEN(StartIo);
    TAKEN(DumpPrepare);
    TAKEN(DumpWrite);
    TAKEN(DumpFlush);
    TAKEN(MaxTargetId);
    TAKEN(MaximumTransferLength);
    TAKEN(MaximumPhysicalPages);
    TAKEN(QueueDepth);
    TAKEN(DmaAdapter);
    TAKEN(ChannelObject);
    HOST_CHECK(Port->PortNumber == Offer.Channel && MaxTargetId == DISKS);

    HOST_CHECK(Port->InterruptFlags == PORT_INT_FLAG_IS_IO_ACTIVE && Port->FreeSlotsBitmap == 0xF && Port->MaxSlotsBitmap == 0xF);
    HOST_CHECK(Port->LastUsedSlot == 31 && Port->ActiveSlotsBitmap == 0 && IsListEmpty(&Port->PortQueueList));
    HOST_CHECK(PORT_FLAGS == OWN_FLAGS);
    HOST_CHECK((PVOID)Port->Worker.Thread == &ThreadObject && Port->Worker.InternalRequest.Complete == AtaPortCompleteInternalRequest);
    HOST_CHECK(Port->Worker.Dpc.DeferredRoutine == AtaPortWorkerSignalDpc && Port->Worker.Dpc.DeferredContext == Port);
    HOST_CHECK(Port->Worker.NotificationDpc.DeferredRoutine != NULL && Port->Worker.NotificationDpc.DeferredContext == Port);
    HOST_CHECK(Port->QueueStoppedEvent.Header.Type == NotificationEvent && Port->Worker.CompletionEvent.Header.Type == NotificationEvent &&
               Port->Worker.EnumerationEvent.Header.Type == NotificationEvent && Port->Worker.ThreadEvent.Header.Type == NotificationEvent);
    List = (PSCATTER_GATHER_LIST)Port->LocalSgListBuffer;
    HOST_CHECK(List->NumberOfElements == 1 && List->Elements[0].Length == ATA_LOCAL_BUFFER_SIZE);
    HOST_CHECK(List->Elements[0].Address.QuadPart == MmGetPhysicalAddress(Port->LocalBuffer).QuadPart);

    HOST_CHECK(HasLink(L"\\Device\\ScsiPort0", L"\\Device\\Ide\\IdePort0") && HasLink(L"\\DosDevices\\Scsi0:", L"\\Device\\Ide\\IdePort0"));
    HOST_CHECK(Channel->ScsiPortNumber == 0);
    Remove();
    NOTHING_HELD("removal");
}

static VOID TestPortFlags(VOID)
{
    static const struct { ULONG Offered, Modes; BOOLEAN Simplex; ULONG Expected; } Cases[] =
    {
        {0, PIO_ALL, FALSE, PORT_FLAG_PIO_ONLY},
        {0, PIO_ALL | MWDMA_ALL, FALSE, 0},
        {ATA_CHANNEL_FLAG_PIO_VIA_DMA, UDMA_ALL, FALSE, PORT_FLAG_PIO_VIA_DMA},
        {ATA_CHANNEL_FLAG_IS_EXTERNAL, UDMA_ALL, FALSE, PORT_FLAG_IS_EXTERNAL},
        {ATA_CHANNEL_FLAG_NCQ, UDMA_ALL, FALSE, PORT_FLAG_NCQ},
        {ATA_CHANNEL_FLAG_IS_AHCI, UDMA_ALL, FALSE, PORT_FLAG_IS_AHCI},
        {ATA_CHANNEL_FLAG_PIO_FOR_LBA48_XFER, UDMA_ALL, FALSE, PORT_FLAG_PIO_FOR_LBA48_XFER},
        {0, UDMA_ALL, TRUE, PORT_FLAG_IS_SIMPLEX},
        {0x1F, UDMA_ALL, FALSE,
         PORT_FLAG_PIO_VIA_DMA | PORT_FLAG_IS_EXTERNAL | PORT_FLAG_NCQ | PORT_FLAG_IS_AHCI | PORT_FLAG_PIO_FOR_LBA48_XFER},
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        World();
        Offer.Flags = Cases[i].Offered;
        Offer.TransferModeSupported = Cases[i].Modes;
        Offer.HwSyncObject = Cases[i].Simplex ? (PVOID)0x2000 : NULL;
        HOST_CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS);
        HOST_CHECK_MSG(PORT_FLAGS == (OWN_FLAGS | Cases[i].Expected), "case %u: %#x", i, Port->PortFlags);
        HOST_CHECK(Port->HwSyncObject == Offer.HwSyncObject);
        /* A channel that moves every PIO transfer with DMA maps no memory */
        HOST_CHECK(Held.Mappings == !(Cases[i].Offered & ATA_CHANNEL_FLAG_PIO_VIA_DMA) && (Port->ReservedVaSpace != NULL) == Held.Mappings);
        Remove();
        FdoDeletes = LowerCalls[IRP_MN_REMOVE_DEVICE] = 0;
        NOTHING_HELD("removal");
    }
}

static VOID TestStartFailsBelow(VOID)
{
    World();
    LowerStatus[IRP_MN_START_DEVICE] = STATUS_DEVICE_CONFIGURATION_ERROR;
    HOST_CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_DEVICE_CONFIGURATION_ERROR);
    EXPECT("down(0)");
    NOTHING_HELD("a start that fails below");
    Remove();
    NOTHING_HELD("removal");
}

/* After any step that fails the PnP manager removes the device, and then nothing is left */
static ULONG CallToFail;
static BOOLEAN Reached;
static VOID TestEveryFailure(VOID)
{
    static const NTSTATUS Allowed[] = {STATUS_INSUFFICIENT_RESOURCES, STATUS_NOT_SUPPORTED, STATUS_IO_DEVICE_ERROR};
    NTSTATUS Status;
    ULONG i;

    World();
    Calls = 0;
    FailingCall = CallToFail;
    Status = Pnp(IRP_MN_START_DEVICE);
    Reached = Calls >= CallToFail;
    if (!NT_SUCCESS(Status))
    {
        for (i = 0; i < RTL_NUMBER_OF(Allowed) && Allowed[i] != Status; i++)
            ;
        HOST_CHECK_MSG(i < RTL_NUMBER_OF(Allowed), "call %u: the start ends with %x", CallToFail, Status);
        HOST_CHECK_MSG(!Held.Attached, "call %u: the channel stays attached", CallToFail);
    }
    HOST_CHECK_MSG(!Held.Handles, "call %u: %d handles are left", CallToFail, Held.Handles);
    FailingCall = 0;
    Remove();
    NOTHING_HELD("a start that fails");
}

/* The links take the first free number. A DOS name that is taken is no reason to fail */
static VOID TestLinkNumbers(VOID)
{
    UNICODE_STRING Name, Target;

    World();
    RtlInitUnicodeString(&Target, L"\\Device\\Other");
    RtlInitUnicodeString(&Name, L"\\Device\\ScsiPort0");
    IoCreateSymbolicLink(&Name, &Target);
    RtlInitUnicodeString(&Name, L"\\Device\\ScsiPort1");
    IoCreateSymbolicLink(&Name, &Target);
    RtlInitUnicodeString(&Name, L"\\DosDevices\\Scsi2:");
    IoCreateSymbolicLink(&Name, &Target);
    Configuration.ScsiPortCount = 2;
    HOST_CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(Channel->ScsiPortNumber == 2 && Configuration.ScsiPortCount == 3 && CountLinks() == 4);
    HOST_CHECK(HasLink(L"\\Device\\ScsiPort2", L"\\Device\\Ide\\IdePort0") && HasLink(L"\\DosDevices\\Scsi2:", L"\\Device\\Other"));
    Remove();
    HOST_CHECK(Configuration.ScsiPortCount == 2);
    HOST_CHECK(HasLink(L"\\Device\\ScsiPort0", L"\\Device\\Other") && HasLink(L"\\Device\\ScsiPort1", L"\\Device\\Other"));
    HOST_CHECK_MSG(HasLink(L"\\DosDevices\\Scsi2:", L"\\Device\\Other"), "the link of somebody else is deleted");
}
static VOID TestNoLinkFree(VOID)
{
    UNICODE_STRING Name, Target;

    World();
    RtlInitUnicodeString(&Target, L"\\Device\\Other");
    RtlInitUnicodeString(&Name, L"\\Device\\ScsiPort0");
    IoCreateSymbolicLink(&Name, &Target);
    HOST_CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_OBJECT_NAME_COLLISION);
    HOST_CHECK(Configuration.ScsiPortCount == 0 && CountLinks() == 1 && !Held.Attached);
    Remove();
    HOST_CHECK(CountLinks() == 1 && Configuration.ScsiPortCount == 0);
    Links[0][0] = 0;
    NOTHING_HELD("removal");
}

/* A device may be started again without a stop, when its driver reports that its resources have changed */
static VOID TestStartAgain(VOID)
{
    World();
    Start();
    Port->Worker.EnumerationEvent.Header.SignalState = 1;
    HOST_CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS);
    RUNNING();
    EXPECT("down(0)");
    HOST_CHECK_MSG(Port->Worker.EnumerationEvent.Header.SignalState == 1, "the event that somebody waits for is set up again");
    HOST_CHECK(ThreadsMade == 1 && TimersMade == 1 && Attaches == 1);
    Remove();
    NOTHING_HELD("removal");
}

/* STOP ***********************************************************************/

static VOID TestStop(VOID)
{
    World();
    Start();
    HOST_CHECK(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
    EXPECT("detach down(4)");
    HOST_CHECK_MSG(LastStatusBelow == STATUS_SUCCESS, "the parent gets the stop with %x", LastStatusBelow);
    HOST_CHECK(!Held.Attached && !Held.Enabled && Held.Threads == 1);
    HOST_CHECK(CountLinks() == 2 && Configuration.ScsiPortCount == 1);
    /* The channel is stopped already */
    HOST_CHECK(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
    EXPECT("down(4)");
    Remove();
    NOTHING_HELD("removal of a stopped channel");
}
static VOID TestStopWithoutStart(VOID)
{
    World();
    HOST_CHECK(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
    EXPECT("down(4)");
    Remove();
    NOTHING_HELD("removal");
}
static VOID TestStopWaitsForThread(VOID)
{
    World();
    Start();
    ThreadBusy = TRUE;
    Port->InterruptFlags = 0;
    HOST_CHECK(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
    EXPECT("detach down(4)");
    HOST_CHECK(Delays == 3);
    Remove();
    NOTHING_HELD("removal");
}
static VOID TestWorkWhileStopping(VOID)
{
    World();
    Start();
    WorkAtDetach = 2;
    HOST_CHECK(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
    EXPECT("detach detach detach down(4)");
    HOST_CHECK(Delays == 6 && !Held.Attached);
    Remove();
    NOTHING_HELD("removal");
}
static VOID TestRestart(VOID)
{
    PVOID Buffer;

    World();
    Start();
    Buffer = Port->LocalBuffer;
    HOST_CHECK(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
    Log[0] = 0;
    Port->Worker.EnumerationEvent.Header.SignalState = 1;
    Offer.MaximumTransferLength = 0x10000;
    Offer.InterruptObject = (PVOID)0x3005;
    Offer.Flags = ATA_CHANNEL_FLAG_IS_EXTERNAL;
    HOST_CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS);
    RUNNING();
    EXPECT("down(0) interface attach");
    HOST_CHECK_MSG(Port->MaximumTransferLength == 0x10000 && Port->InterruptObject == (PVOID)0x3005, "the channel keeps the old resources");
    HOST_CHECK(Port->LocalBuffer == Buffer && ThreadsMade == 1 && TimersMade == 1);
    HOST_CHECK_MSG(Port->Worker.EnumerationEvent.Header.SignalState == 1, "the events of the living thread are set up again");
    HOST_CHECK(PORT_FLAGS == (OWN_FLAGS | PORT_FLAG_IS_EXTERNAL));

    HOST_CHECK(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
    Offer.Flags = 0;
    HOST_CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK_MSG(PORT_FLAGS == OWN_FLAGS, "the port keeps old flags: %#x", Port->PortFlags);
    Remove();
    NOTHING_HELD("removal after a restart");
}
static VOID TestRestartFails(VOID)
{
    World();
    Start();
    HOST_CHECK(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
    Calls = 0;
    FailingCall = 2;
    HOST_CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_NOT_SUPPORTED);
    FailingCall = 0;
    HOST_CHECK(!Held.Attached);
    Remove();
    NOTHING_HELD("removal after a restart that fails");
}

/* REMOVAL ********************************************************************/

static VOID Scan(ULONG Expected)
{
    IO_STACK_LOCATION Parameters = {0};
    PDEVICE_RELATIONS Relations;
    ULONG i;

    Parameters.Parameters.QueryDeviceRelations.Type = BusRelations;
    HOST_CHECK(PnpWith(IRP_MN_QUERY_DEVICE_RELATIONS, &Parameters, 0) == STATUS_SUCCESS);
    HOST_CHECK(LastStatusBelow == STATUS_SUCCESS);
    Relations = (PDEVICE_RELATIONS)Irp->IoStatus.Information;
    HOST_CHECK_MSG(Relations->Count == Expected, "%u devices are reported, expected %u", Relations->Count, Expected);
    for (i = 0; i < Relations->Count; i++)
        ObfDereferenceObject(Relations->Objects[i]);
    Log[0] = 0;
}
static PATAPORT_DEVICE_EXTENSION DeviceAt(ULONG Target)
{
    return AtaFdoFindDeviceByPath(Channel, AtaMarshallScsiAddress(Port->PortNumber, Target, 0), NULL);
}
static VOID SendToChild(PDEVICE_OBJECT Pdo, UCHAR Minor, NTSTATUS Expected)
{
    PIRP ChildIrp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(ChildIrp);
    NTSTATUS Status;

    ChildIrp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = Minor;
    Status = IofCallDriver(Pdo, ChildIrp);
    HOST_CHECK_MSG(Status == Expected, "request %x of a disk ends with %x, expected %x", Minor, Status, Expected);
}

/* The device object of the port is gone for everybody when the hardware is, while handles are still open */
static VOID TestSurpriseRemoval(VOID)
{
    World();
    Start();
    Scan(DISKS);
    LowerStatus[IRP_MN_SURPRISE_REMOVAL] = STATUS_PENDING;
    HOST_CHECK(Pnp(IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS);
    EXPECT("detach end down(17)");
    HOST_CHECK_MSG(LastStatusBelow == STATUS_SUCCESS, "the parent gets the surprise removal with %x", LastStatusBelow);
    HOST_CHECK(!Held.Threads && !Held.Attached && !TimerRuns && !Held.Names && !Held.Enabled && FdoDeletes == 0 && DevicesDeleted == 0);
    HOST_CHECK_MSG(CountLinks() == 0 && Configuration.ScsiPortCount == 0, "%u links and %u ports are left of hardware that is gone", CountLinks(),
                   Configuration.ScsiPortCount);
    Remove();
    HOST_CHECK(DevicesDeleted == DISKS);
    NOTHING_HELD("removal after a surprise removal");
}
static VOID TestSurpriseWithoutStart(VOID)
{
    World();
    HOST_CHECK(Pnp(IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS);
    Remove();
    NOTHING_HELD("removal");
}

static VOID TestRemoval(VOID)
{
    PATAPORT_CHANNEL_EXTENSION Copy = Channel;
    ULONG i;

    World();
    Copy = Channel;
    Start();
    Scan(DISKS);
    HOST_CHECK(DeviceAt(0) && DeviceAt(1) && DeviceAt(2));
    Remove();
    EXPECT("detach end down(2)");
    HOST_CHECK(DevicesDeleted == DISKS && DeletedDevices[DISKS] == Fdo && Copy == Channel);
    for (i = 0; i <= DISKS; i++)
        HOST_CHECK_MSG(DeletedLocks[i] == 0, "object %u is deleted and would still take requests", i);
    NOTHING_HELD("removal");
}

/* A device is deleted after the last use of it, and is out of the list by then */
static ULONG StillUsed;
static VOID TestRemovalWaitsForDevice(VOID)
{
    PATAPORT_DEVICE_EXTENSION DevExt;

    World();
    Start();
    Scan(DISKS);
    DevExt = AtaFdoFindDeviceByPath(Channel, AtaMarshallScsiAddress(Port->PortNumber, 1, 0), &StillUsed);
    HOST_CHECK(DevExt && DevExt->Common.RemoveLock.Common.IoCount == 2);
    StillUsed = 1;
    Remove();
    HOST_CHECK_MSG(StillUsed == 2, "the device is deleted while it is used");
}
VOID IoReleaseRemoveLockAndWaitEx(PIO_REMOVE_LOCK Lock, PVOID Tag, ULONG Size)
{
    Lock->Common.Removed = TRUE;
    IoReleaseRemoveLockEx(Lock, Tag, Size);
    IoReleaseRemoveLockEx(Lock, Tag, Size);
    if (StillUsed == 1 && Lock->Common.IoCount == 1)
    {
        StillUsed = 2;
        IoReleaseRemoveLockEx(Lock, &StillUsed, Size);
    }
    HOST_CHECK_MSG(Lock->Common.IoCount == 0, "a removal waits for good for %d reference(s)", (int)Lock->Common.IoCount);
}

/* OTHER REQUESTS *************************************************************/

static VOID TestPassedRequests(VOID)
{
    static const UCHAR Agreed[] = {IRP_MN_QUERY_STOP_DEVICE, IRP_MN_QUERY_REMOVE_DEVICE, IRP_MN_CANCEL_STOP_DEVICE, IRP_MN_CANCEL_REMOVE_DEVICE};
    static const UCHAR Unknown[] = {IRP_MN_QUERY_RESOURCES, IRP_MN_QUERY_CAPABILITIES, IRP_MN_QUERY_ID, IRP_MN_QUERY_INTERFACE + 0x10, IRP_MN_EJECT};
    IO_STACK_LOCATION Parameters = {0};
    ULONG i;

    World();
    Start();
    for (i = 0; i < RTL_NUMBER_OF(Agreed); i++)
    {
        HOST_CHECK(Pnp(Agreed[i]) == STATUS_SUCCESS);
        HOST_CHECK(LowerCalls[Agreed[i]] == 1 && LastStatusBelow == STATUS_SUCCESS);
    }
    for (i = 0; i < RTL_NUMBER_OF(Unknown); i++)
    {
        HOST_CHECK(Pnp(Unknown[i]) == STATUS_NOT_SUPPORTED);
        HOST_CHECK(LowerCalls[Unknown[i]] == 1 && LastStatusBelow == STATUS_NOT_SUPPORTED);
    }
    Parameters.Parameters.QueryDeviceRelations.Type = RemovalRelations;
    HOST_CHECK(PnpWith(IRP_MN_QUERY_DEVICE_RELATIONS, &Parameters, 0) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(LowerCalls[IRP_MN_QUERY_DEVICE_RELATIONS] == 1 && Irp->IoStatus.Information == 0 && Scans == 0);
    HOST_CHECK(Channel->Common.RemoveLock.Common.IoCount == 1);
    RUNNING();
    Remove();
}

static VOID TestUsage(VOID)
{
    static const DEVICE_USAGE_NOTIFICATION_TYPE Types[] = {DeviceUsageTypePaging, DeviceUsageTypeHibernation, DeviceUsageTypeDumpFile};
    IO_STACK_LOCATION Parameters = {0};
    PLONG Counts[3];
    ULONG i;

    World();
    Start();
    Counts[0] = (PLONG)&Channel->Common.PageFiles;
    Counts[1] = (PLONG)&Channel->Common.HibernateFiles;
    Counts[2] = (PLONG)&Channel->Common.DumpFiles;
    HOST_CHECK(Pnp(IRP_MN_QUERY_PNP_DEVICE_STATE) == STATUS_SUCCESS && Irp->IoStatus.Information == 0);
    for (i = 0; i < 3; i++)
    {
        Parameters.Parameters.UsageNotification.Type = Types[i];
        Parameters.Parameters.UsageNotification.InPath = TRUE;
        LowerCalls[IRP_MN_DEVICE_USAGE_NOTIFICATION] = 0;
        HOST_CHECK(PnpWith(IRP_MN_DEVICE_USAGE_NOTIFICATION, &Parameters, 0) == STATUS_SUCCESS);
        HOST_CHECK_MSG(LowerCalls[IRP_MN_DEVICE_USAGE_NOTIFICATION] == 1, "the parent gets the notification %u times",
                       LowerCalls[IRP_MN_DEVICE_USAGE_NOTIFICATION]);
        HOST_CHECK_MSG(LastStatusBelow == STATUS_SUCCESS, "the parent gets the notification with %x", LastStatusBelow);
        HOST_CHECK(*Counts[i] == 1);
        HOST_CHECK(Pnp(IRP_MN_QUERY_PNP_DEVICE_STATE) == STATUS_SUCCESS && Irp->IoStatus.Information == PNP_DEVICE_NOT_DISABLEABLE);

        /* What the parent refuses is not counted */
        LowerStatus[IRP_MN_DEVICE_USAGE_NOTIFICATION] = STATUS_DEVICE_BUSY;
        LowerCalls[IRP_MN_DEVICE_USAGE_NOTIFICATION] = 0;
        HOST_CHECK(PnpWith(IRP_MN_DEVICE_USAGE_NOTIFICATION, &Parameters, 0) == STATUS_DEVICE_BUSY);
        HOST_CHECK_MSG(LowerCalls[IRP_MN_DEVICE_USAGE_NOTIFICATION] == 1, "the parent gets a refused notification %u times",
                       LowerCalls[IRP_MN_DEVICE_USAGE_NOTIFICATION]);
        HOST_CHECK(*Counts[i] == 1);
        LowerStatus[IRP_MN_DEVICE_USAGE_NOTIFICATION] = STATUS_SUCCESS;

        Parameters.Parameters.UsageNotification.InPath = FALSE;
        HOST_CHECK(PnpWith(IRP_MN_DEVICE_USAGE_NOTIFICATION, &Parameters, 0) == STATUS_SUCCESS);
        HOST_CHECK(*Counts[i] == 0);
    }
    HOST_CHECK(Channel->Common.RemoveLock.Common.IoCount == 1);
    Remove();
}

/* ENUMERATION ****************************************************************/

static VOID TestScan(VOID)
{
    PATAPORT_DEVICE_EXTENSION First, Second;
    ULONG Before;

    World();
    Start();
    DiskStatus[0] = DiskStatus[2] = DEV_STATUS_SAME_DEVICE;
    DiskStatus[1] = DEV_STATUS_NO_DEVICE;
    Scan(2);
    HOST_CHECK(DeviceAt(0) && !DeviceAt(1) && DeviceAt(2) && TimingRequests == 1);
    First = DeviceAt(0);
    Second = DeviceAt(2);
    Scan(2);
    HOST_CHECK(DeviceAt(0) == First && DeviceAt(2) == Second && TimingRequests == 1);

    /* A disk that comes between the two */
    DiskStatus[1] = DEV_STATUS_SAME_DEVICE;
    Scan(3);
    HOST_CHECK(DeviceAt(1) && TimingRequests == 2);

    /* A disk that goes is not reported, and is deleted by its own removal */
    DiskStatus[0] = DEV_STATUS_NO_DEVICE;
    Scan(2);
    HOST_CHECK(!DeviceAt(0) && First->ReportedMissing);
    Before = DevicesDeleted;
    SendToChild(First->Common.Self, IRP_MN_SURPRISE_REMOVAL, STATUS_SUCCESS);
    HOST_CHECK(DevicesDeleted == Before && Channel->PdoList.Next == &First->ListEntry);
    SendToChild(First->Common.Self, IRP_MN_REMOVE_DEVICE, STATUS_SUCCESS);
    HOST_CHECK(DevicesDeleted == Before + 1);
    HOST_CHECK_MSG(Channel->PdoList.Next != &First->ListEntry, "the list still has the device that is deleted");
}

/* Another disk in the place of the first one: both changes are reported by the same scan */
static VOID TestSwappedDisk(VOID)
{
    PATAPORT_DEVICE_EXTENSION Old, New;

    World();
    Start();
    Scan(DISKS);
    Old = DeviceAt(1);
    DiskStatus[1] = DEV_STATUS_NEW_DEVICE;
    Scan(DISKS);
    New = DeviceAt(1);
    HOST_CHECK(New && New != Old && Old->ReportedMissing);
    HOST_CHECK(!New->ReportedMissing && !New->NotPresent);
}

/* A filter above the port may report devices of its own */
static PDEVICE_RELATIONS OthersRelations(VOID)
{
    PDEVICE_RELATIONS Relations = ExAllocatePoolWithTag(PagedPool, sizeof(*Relations) + sizeof(PVOID), 'tset');

    Relations->Count = 2;
    Relations->Objects[0] = (PVOID)0x7000;
    Relations->Objects[1] = (PVOID)0x7100;
    ObfReferenceObject(Relations->Objects[0]);
    ObfReferenceObject(Relations->Objects[1]);
    return Relations;
}
static VOID TestScanKeepsRelations(VOID)
{
    IO_STACK_LOCATION Parameters = {0};
    PDEVICE_RELATIONS Relations;
    ULONG Frees;

    World();
    Start();
    Relations = OthersRelations();
    Frees = HostPoolFrees;
    Parameters.Parameters.QueryDeviceRelations.Type = BusRelations;
    HOST_CHECK(PnpWith(IRP_MN_QUERY_DEVICE_RELATIONS, &Parameters, (ULONG_PTR)Relations) == STATUS_SUCCESS);
    Relations = (PDEVICE_RELATIONS)Irp->IoStatus.Information;
    HOST_CHECK_MSG(Relations->Count == DISKS + 2, "%u devices are reported, expected %u", Relations->Count, DISKS + 2);
    if (Relations->Count == DISKS + 2)
    {
        HOST_CHECK(Relations->Objects[0] == (PVOID)0x7000 && Relations->Objects[1] == (PVOID)0x7100);
        HOST_CHECK(Relations->Objects[2] == DeviceAt(0)->Common.Self && Relations->Objects[4] == DeviceAt(2)->Common.Self);
    }
    HOST_CHECK(HostPoolFrees > Frees);
}

/* Without memory for the answer the request fails here, and what others reported stays theirs */
static VOID TestScanWithoutMemory(VOID)
{
    IO_STACK_LOCATION Parameters = {0};

    World();
    Start();
    Scan(DISKS);
    Parameters.Parameters.QueryDeviceRelations.Type = BusRelations;
    LowerCalls[IRP_MN_QUERY_DEVICE_RELATIONS] = 0;
    HostPoolFailAfter = 0;
    HOST_CHECK(PnpWith(IRP_MN_QUERY_DEVICE_RELATIONS, &Parameters, 0) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(LowerCalls[IRP_MN_QUERY_DEVICE_RELATIONS] == 0 && Irp->IoStatus.Information == 0);
    HOST_CHECK(Channel->Common.RemoveLock.Common.IoCount == 1);
    Remove();
}
static VOID TestJoinWithoutMemory(VOID)
{
    IO_STACK_LOCATION Parameters = {0};
    PDEVICE_RELATIONS Relations;
    LONG i, References, Pool;

    World();
    Start();
    Scan(DISKS);
    Parameters.Parameters.QueryDeviceRelations.Type = BusRelations;
    References = HostObjectReferences;
    Pool = HostPoolAllocations - HostPoolFrees;
    for (i = 0; i < 2; i++)
    {
        Relations = OthersRelations();
        HostPoolFailAfter = i;
        HOST_CHECK(PnpWith(IRP_MN_QUERY_DEVICE_RELATIONS, &Parameters, (ULONG_PTR)Relations) == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(Irp->IoStatus.Information == 0);
        HOST_CHECK_MSG(HostObjectReferences == References, "allocation %d: %d references are left", i, HostObjectReferences - References);
        HOST_CHECK_MSG((LONG)(HostPoolAllocations - HostPoolFrees) == Pool, "allocation %d: memory is left", i);
    }
    HostPoolFailAfter = -1;
    Remove();
}

/* There is no thread that could answer */
static VOID TestScanWithoutThread(VOID)
{
    IO_STACK_LOCATION Parameters = {0};

    World();
    Parameters.Parameters.QueryDeviceRelations.Type = BusRelations;
    PnpWith(IRP_MN_QUERY_DEVICE_RELATIONS, &Parameters, 0);
    HOST_CHECK(Irp->IoStatus.Information == 0);
    Start();
    Scan(DISKS);
    HOST_CHECK(Pnp(IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS);
    PnpWith(IRP_MN_QUERY_DEVICE_RELATIONS, &Parameters, 0);
    HOST_CHECK(Irp->IoStatus.Information == 0);
    Remove();
}

/* THE LIST *******************************************************************/

static ULONG ListPath = 2;
static PATAPORT_DEVICE_EXTENSION NewDevice(ULONG Target, ULONG Lun)
{
    PATAPORT_DEVICE_EXTENSION DevExt = calloc(1, sizeof(*DevExt));

    DevExt->Device.AtaScsiAddress = AtaMarshallScsiAddress(ListPath, Target, Lun);
    DevExt->ListEntry.Next = (PVOID)0xBAD0;
    IoInitializeRemoveLock(&DevExt->Common.RemoveLock, ATAPORT_TAG, 0, 0);
    return DevExt;
}
static VOID ExpectList(int Line, ULONG Count, ...)
{
    PSINGLE_LIST_ENTRY Entry = Channel->PdoList.Next;
    va_list Devices;
    ULONG i;

    va_start(Devices, Count);
    for (i = 0; i < Count; i++, Entry = Entry->Next)
    {
        PATAPORT_DEVICE_EXTENSION Expected = va_arg(Devices, PATAPORT_DEVICE_EXTENSION);

        if (Entry != &Expected->ListEntry)
        {
            HOST_CHECK_MSG(FALSE, "line %d: place %u of the list is wrong", Line, i);
            va_end(Devices);
            return;
        }
    }
    va_end(Devices);
    HOST_CHECK_MSG(Entry == NULL, "line %d: the list goes on after %u devices", Line, Count);
}
#define LIST(...) ExpectList(__LINE__, __VA_ARGS__)

static VOID TestListOrder(VOID)
{
    PATAPORT_DEVICE_EXTENSION A = NewDevice(0, 0), B = NewDevice(1, 0), C = NewDevice(1, 1), D = NewDevice(5, 0);

    World();
    LIST(0);
    AtaFdoDeviceListInsert(Channel, C, TRUE);
    LIST(1, C);
    AtaFdoDeviceListInsert(Channel, A, TRUE);
    LIST(2, A, C);
    AtaFdoDeviceListInsert(Channel, D, TRUE);
    LIST(3, A, C, D);
    AtaFdoDeviceListInsert(Channel, B, TRUE);
    LIST(4, A, B, C, D);

    AtaFdoDeviceListInsert(Channel, C, FALSE);
    LIST(3, A, B, D);
    AtaFdoDeviceListInsert(Channel, D, FALSE);
    LIST(2, A, B);
    AtaFdoDeviceListInsert(Channel, A, FALSE);
    LIST(1, B);
    AtaFdoDeviceListInsert(Channel, B, FALSE);
    LIST(0);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && Channel->PdoListLock == 0);

    /* A device that is not in the list leaves it as it is */
    AtaFdoDeviceListInsert(Channel, A, TRUE);
    AtaFdoDeviceListInsert(Channel, D, TRUE);
    B->ListEntry.Next = &C->ListEntry;
    AtaFdoDeviceListInsert(Channel, B, FALSE);
    LIST(2, A, D);
}

/* A new disk comes while the old one of the same place is not removed yet */
static VOID TestSamePlace(VOID)
{
    PATAPORT_DEVICE_EXTENSION A = NewDevice(0, 0), Old = NewDevice(1, 0), New = NewDevice(1, 0), Newest = NewDevice(1, 0), Z = NewDevice(2, 0);
    ATA_SCSI_ADDRESS Address = AtaMarshallScsiAddress(2, 1, 0);
    ULONG i;

    for (i = 0; i < 3; i++)
    {
        World();
        Old->RemovalPending = New->RemovalPending = FALSE;
        AtaFdoDeviceListInsert(Channel, A, TRUE);
        AtaFdoDeviceListInsert(Channel, Old, TRUE);
        AtaFdoDeviceListInsert(Channel, Z, TRUE);
        HOST_CHECK(AtaFdoFindDeviceByPath(Channel, Address, NULL) == Old);
        Old->RemovalPending = TRUE;
        HOST_CHECK(AtaFdoFindDeviceByPath(Channel, Address, NULL) == NULL);
        AtaFdoDeviceListInsert(Channel, New, TRUE);
        LIST(4, A, Old, New, Z);
        HOST_CHECK(AtaFdoFindDeviceByPath(Channel, Address, NULL) == New);
        if (i == 0)
        {
            AtaFdoDeviceListInsert(Channel, Old, FALSE);
            LIST(3, A, New, Z);
        }
        else if (i == 1)
        {
            AtaFdoDeviceListInsert(Channel, New, FALSE);
            LIST(3, A, Old, Z);
        }
        else
        {
            New->RemovalPending = TRUE;
            AtaFdoDeviceListInsert(Channel, Newest, TRUE);
            LIST(5, A, Old, New, Newest, Z);
            AtaFdoDeviceListInsert(Channel, Newest, FALSE);
            LIST(4, A, Old, New, Z);
        }
    }
}

/* A walk meets every device once, also those that share a place */
static VOID TestWalk(VOID)
{
    PATAPORT_DEVICE_EXTENSION A = NewDevice(0, 0), Old = NewDevice(1, 0), New = NewDevice(1, 0), Z = NewDevice(2, 0), Seen[8] = {0};
    ATA_SCSI_ADDRESS Address;
    ULONG Count;

    World();
    AtaFdoDeviceListInsert(Channel, A, TRUE);
    AtaFdoDeviceListInsert(Channel, Old, TRUE);
    AtaFdoDeviceListInsert(Channel, Z, TRUE);
    Old->RemovalPending = TRUE;
    AtaFdoDeviceListInsert(Channel, New, TRUE);

    Address.AsULONG = 0;
    for (Count = 0; Count < 8 && (Seen[Count] = AtaFdoFindNextDeviceByPath(Channel, &Address, FALSE, NULL)) != NULL; Count++)
        HOST_CHECK(Address.TargetId == Count && Address.Lun == 0 && Address.PathId == 2);
    HOST_CHECK_MSG(Count == 3 && Seen[0] == A && Seen[1] == New && Seen[2] == Z, "%u devices are met", Count);

    Address.AsULONG = 0;
    for (Count = 0; Count < 8 && (Seen[Count] = AtaFdoFindNextDeviceByPath(Channel, &Address, TRUE, NULL)) != NULL; Count++)
        ;
    HOST_CHECK_MSG(Count == 4 && Seen[0] == A && Seen[1] == Old && Seen[2] == New && Seen[3] == Z, "%u devices are met with the removed one", Count);

    /* The walk goes on when the device where it stands is taken out */
    Address.AsULONG = 0;
    HOST_CHECK(AtaFdoFindNextDeviceByPath(Channel, &Address, TRUE, NULL) == A && AtaFdoFindNextDeviceByPath(Channel, &Address, TRUE, NULL) == Old);
    AtaFdoDeviceListInsert(Channel, Old, FALSE);
    HOST_CHECK_MSG(AtaFdoFindNextDeviceByPath(Channel, &Address, TRUE, NULL) == New, "a device is left out, because another one was removed");

    New->ReportedMissing = TRUE;
    Address.AsULONG = 0;
    HOST_CHECK(AtaFdoFindNextDeviceByPath(Channel, &Address, TRUE, NULL) == A && AtaFdoFindNextDeviceByPath(Channel, &Address, TRUE, NULL) == Z);
    HOST_CHECK(!AtaFdoFindNextDeviceByPath(Channel, &Address, TRUE, NULL));
    HOST_CHECK(!AtaFdoFindDeviceByPath(Channel, AtaMarshallScsiAddress(2, 1, 0), NULL));
}

/* A disk that is replaced again and again, while the one before is still there */
static VOID SwapManyTimes(VOID)
{
    PATAPORT_DEVICE_EXTENSION A = NewDevice(0, 0), Z = NewDevice(2, 0), Old = NewDevice(1, 0), New;
    ATA_SCSI_ADDRESS Address;
    ULONG i, Wrong = 0;

    World();
    AtaFdoDeviceListInsert(Channel, A, TRUE);
    AtaFdoDeviceListInsert(Channel, Z, TRUE);
    AtaFdoDeviceListInsert(Channel, Old, TRUE);
    for (i = 0; i < 600; i++)
    {
        Old->RemovalPending = TRUE;
        New = NewDevice(1, 0);
        AtaFdoDeviceListInsert(Channel, New, TRUE);
        Address.AsULONG = 0;
        if (AtaFdoFindNextDeviceByPath(Channel, &Address, TRUE, NULL) != A || AtaFdoFindNextDeviceByPath(Channel, &Address, TRUE, NULL) != Old ||
            AtaFdoFindNextDeviceByPath(Channel, &Address, TRUE, NULL) != New || AtaFdoFindNextDeviceByPath(Channel, &Address, TRUE, NULL) != Z ||
            AtaFdoFindDeviceByPath(Channel, AtaMarshallScsiAddress(2, 1, 0), NULL) != New)
        {
            Wrong++;
        }
        AtaFdoDeviceListInsert(Channel, Old, FALSE);
        Old = New;
    }
    HOST_CHECK_MSG(!Wrong, "%u of 600 walks are wrong", Wrong);
    LIST(3, A, Old, Z);
}
static VOID TestManySwaps(VOID) { SwapManyTimes(); }

/* The address of the first device of the first channel is all zeroes, but for the mark that it is valid */
static VOID TestFirstPlace(VOID)
{
    PATAPORT_DEVICE_EXTENSION Old, New, Z;
    ATA_SCSI_ADDRESS Address;
    ULONG i, Wrong = 0;

    ListPath = 0;
    World();
    Old = NewDevice(0, 0);
    Z = NewDevice(1, 0);
    AtaFdoDeviceListInsert(Channel, Z, TRUE);
    AtaFdoDeviceListInsert(Channel, Old, TRUE);
    for (i = 0; i < 600; i++)
    {
        Old->RemovalPending = TRUE;
        New = NewDevice(0, 0);
        AtaFdoDeviceListInsert(Channel, New, TRUE);
        Address.AsULONG = 0;
        if (AtaFdoFindNextDeviceByPath(Channel, &Address, TRUE, NULL) != Old || AtaFdoFindNextDeviceByPath(Channel, &Address, TRUE, NULL) != New ||
            AtaFdoFindNextDeviceByPath(Channel, &Address, TRUE, NULL) != Z || AtaFdoFindNextDeviceByPath(Channel, &Address, TRUE, NULL) != NULL)
        {
            Wrong++;
        }
        AtaFdoDeviceListInsert(Channel, Old, FALSE);
        Old = New;
    }
    HOST_CHECK_MSG(!Wrong, "%u of 600 walks are wrong", Wrong);
}

/* A device that is found with a tag is referenced, and one that takes no reference any more is not found */
static VOID TestReferences(VOID)
{
    PATAPORT_DEVICE_EXTENSION A = NewDevice(0, 0), B = NewDevice(1, 0);
    ATA_SCSI_ADDRESS Address;

    World();
    AtaFdoDeviceListInsert(Channel, A, TRUE);
    AtaFdoDeviceListInsert(Channel, B, TRUE);
    HOST_CHECK(A->Common.RemoveLock.Common.IoCount == 1);
    HOST_CHECK(AtaFdoFindDeviceByPath(Channel, A->Device.AtaScsiAddress, NULL) == A && A->Common.RemoveLock.Common.IoCount == 1);
    HOST_CHECK(AtaFdoFindDeviceByPath(Channel, A->Device.AtaScsiAddress, World) == A && A->Common.RemoveLock.Common.IoCount == 2);
    Address.AsULONG = 0;
    HOST_CHECK(AtaFdoFindNextDeviceByPath(Channel, &Address, FALSE, World) == A && A->Common.RemoveLock.Common.IoCount == 3);
    HOST_CHECK(AtaFdoFindNextDeviceByPath(Channel, &Address, FALSE, World) == B && B->Common.RemoveLock.Common.IoCount == 2);
    HOST_CHECK(AtaFdoFindNextDeviceByPath(Channel, &Address, FALSE, World) == NULL);

    A->Common.RemoveLock.Common.Removed = TRUE;
    HOST_CHECK(AtaFdoFindDeviceByPath(Channel, A->Device.AtaScsiAddress, World) == NULL && A->Common.RemoveLock.Common.IoCount == 3);
    Address.AsULONG = 0;
    HOST_CHECK(AtaFdoFindNextDeviceByPath(Channel, &Address, FALSE, World) == B && Address.TargetId == 1);
    HOST_CHECK(AtaFdoFindDeviceByPath(Channel, A->Device.AtaScsiAddress, NULL) == A);
}

/* RUNNER *********************************************************************/

/* Every case runs in a process of its own. Returns whether the call that has to fail was reached */
static BOOLEAN RunCase(PCSTR Name, VOID (*Case)(VOID), ULONG Call)
{
    ULONG Counts[3] = {0};
    int Pipe[2], Status = 0;
    pid_t Child;

    fflush(NULL);
    if (pipe(Pipe) || (Child = fork()) < 0)
        HostFail("%s: no process", Name);
    if (!Child)
    {
        HostChecks = HostCheckFailures = 0;
        CallToFail = Call;
        alarm(20);
        Case();
        Counts[0] = HostChecks;
        Counts[1] = HostCheckFailures;
        Counts[2] = Reached;
        fflush(NULL);
        _exit(write(Pipe[1], Counts, sizeof(Counts)) == sizeof(Counts) ? 0 : 3);
    }
    close(Pipe[1]);
    waitpid(Child, &Status, 0);
    if (read(Pipe[0], Counts, sizeof(Counts)) != sizeof(Counts) || Status)
    {
        Counts[0]++;
        Counts[1]++;
        Counts[2] = Call != 0;
        fprintf(stderr, "%s: ended early, status %#x\n", Name, Status);
    }
    close(Pipe[0]);
    HostChecks += Counts[0];
    HostCheckFailures += Counts[1];
    if (Call)
        printf("%s(%u): %u checks, %u failures\n", Name, Call, Counts[0], Counts[1]);
    else
        printf("%s: %u checks, %u failures\n", Name, Counts[0], Counts[1]);
    return Counts[2] != 0;
}
#define RUN_CASE(Case) RunCase(#Case, Case, 0)

int main(void)
{
    ULONG Call;

    RUN_CASE(TestStart);
    RUN_CASE(TestPortFlags);
    RUN_CASE(TestStartFailsBelow);
    for (Call = 1; Call < 40 && RunCase("TestEveryFailure", TestEveryFailure, Call); Call++)
        ;
    HOST_CHECK_MSG(Call > 8 && Call < 40, "%u calls were made to fail", Call - 1);
    RUN_CASE(TestLinkNumbers);
    RUN_CASE(TestNoLinkFree);
    RUN_CASE(TestStartAgain);
    RUN_CASE(TestStop);
    RUN_CASE(TestStopWithoutStart);
    RUN_CASE(TestStopWaitsForThread);
    RUN_CASE(TestWorkWhileStopping);
    RUN_CASE(TestRestart);
    RUN_CASE(TestRestartFails);
    RUN_CASE(TestSurpriseRemoval);
    RUN_CASE(TestSurpriseWithoutStart);
    RUN_CASE(TestRemoval);
    RUN_CASE(TestRemovalWaitsForDevice);
    RUN_CASE(TestPassedRequests);
    RUN_CASE(TestUsage);
    RUN_CASE(TestScan);
    RUN_CASE(TestSwappedDisk);
    RUN_CASE(TestScanKeepsRelations);
    RUN_CASE(TestScanWithoutMemory);
    RUN_CASE(TestJoinWithoutMemory);
    RUN_CASE(TestScanWithoutThread);
    RUN_CASE(TestListOrder);
    RUN_CASE(TestSamePlace);
    RUN_CASE(TestWalk);
    RUN_CASE(TestManySwaps);
    RUN_CASE(TestFirstPlace);
    RUN_CASE(TestReferences);
    return HOST_CHECK_DONE();
}
