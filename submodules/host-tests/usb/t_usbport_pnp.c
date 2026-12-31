/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Plug and play requests of a USB host controller and its root hub, and a root hub that is disabled and enabled again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_devices.h"
#include "drivers/usb/usbport/rhrequest.c"
#include "drivers/usb/usbport/rhstatus.c"
#include "drivers/usb/usbport/roothub.c"
#include "drivers/usb/usbport/iface.c"
#include "drivers/usb/usbport/waitwake.c"
#include "drivers/usb/usbport/power.c"
#include "usbport_pnp.h"
#include "drivers/usb/usbport/fdostart.c"
#include <stdlib.h>

#define UNCHANGED STATUS_NOT_SUPPORTED
#define PORTS     2

typedef struct
{
    IRP Irp;
    IO_STACK_LOCATION Stack[5];
} PNP_IRP;

typedef struct
{
    ULONG Flags, Version;
    const WCHAR *Ids; /* the hardware IDs, each with its terminator */
    ULONG IdsLength;
    const WCHAR *Id;
} KIND;

#define IDS(Text) Text, sizeof(Text)
static const KIND Kinds[] =
{
    { USB_MINIPORT_FLAGS_INTERRUPT | USB_MINIPORT_FLAGS_PORT_IO, USB_MINIPORT_VERSION_UHCI,
      IDS(L"USB\\ROOT_HUB&VID8086&PID24CD&REV0031\0USB\\ROOT_HUB&VID8086&PID24CD\0USB\\ROOT_HUB\0"), L"USB\\ROOT_HUB" },
    { USB_MINIPORT_FLAGS_INTERRUPT | USB_MINIPORT_FLAGS_MEMORY_IO | USB_MINIPORT_FLAGS_USB2, USB_MINIPORT_VERSION_EHCI,
      IDS(L"USB\\ROOT_HUB20&VID8086&PID24CD&REV0031\0USB\\ROOT_HUB20&VID8086&PID24CD\0USB\\ROOT_HUB20\0"), L"USB\\ROOT_HUB20" },
    { USB_MINIPORT_FLAGS_INTERRUPT | USB_MINIPORT_FLAGS_MEMORY_IO | USB_MINIPORT_FLAGS_USB3, USB_MINIPORT_VERSION_XHCI,
      IDS(L"USB\\ROOT_HUB30&VID8086&PID24CD&REV0031\0USB\\ROOT_HUB30&VID8086&PID24CD\0USB\\ROOT_HUB30\0"), L"USB\\ROOT_HUB30" },
};

static DEVICE_OBJECT Lower, LowerPdo, Filter, Children[3];
static DRIVER_OBJECT Driver, Bus, FilterDriver;
static PNP_IRP Request, Built, Wake;

/* The bus driver and the object manager */
static NTSTATUS LowerStatus;
static ULONG_PTR SeenInformation;
static ULONG TakenNames, Created, CreatedFlags;
static NTSTATUS CreateStatus;
static WCHAR CreatedName[32];
static BOOLEAN IsFdoDeleted, IsPdoDeleted, HasCreatedPdo;
static LONG Names, EnabledNames, Keys;
static NTSTATUS RegisterStatus;

/* The miniport */
static MPSTATUS ResumeStatus, StartStatus;
static ULONG IrqUnlocked, HubCallbacks;

VOID USBPORT_FreeDumpContext(PUSBPORT_DUMP_CONTEXT Context)
{
    HOST_CHECK(!Context);
}

VOID NTAPI IoInvalidateDeviceState(PDEVICE_OBJECT DeviceObject)
{
    HOST_CHECK(DeviceObject == &LowerPdo);
}

VOID NTAPI KeFlushQueuedDpcs(VOID)
{
    CHECK_PASSIVE("KeFlushQueuedDpcs");
}

static BOOLEAN IsSame(const WCHAR *Left, const WCHAR *Right)
{
    while (*Left && *Left == *Right)
        Left++, Right++;
    return *Left == *Right;
}

static BOOLEAN IsDone(PNP_IRP *Pnp)
{
    return Pnp->Irp.Type != IO_TYPE_IRP;
}

/* The names of devices that other controllers have are taken */
NTSTATUS NTAPI IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG ExtensionSize, PUNICODE_STRING Name, DEVICE_TYPE Type, ULONG Characteristics,
                              BOOLEAN Exclusive, PDEVICE_OBJECT *DeviceObject)
{
    CHECK_PASSIVE("IoCreateDevice");
    HOST_CHECK(DriverObject == &Driver && Name && !Exclusive && Type == FILE_DEVICE_BUS_EXTENDER);
    HOST_CHECK(ExtensionSize == sizeof(USBPORT_RHDEVICE_EXTENSION) && Name->Length < sizeof(CreatedName));
    memset(CreatedName, 0, sizeof(CreatedName));
    memcpy(CreatedName, Name->Buffer, Name->Length);
    if (TakenNames)
    {
        TakenNames--;
        return STATUS_OBJECT_NAME_COLLISION;
    }
    if (!NT_SUCCESS(CreateStatus))
        return CreateStatus;
    HOST_CHECK(!HasCreatedPdo);
    Created++;
    HasCreatedPdo = TRUE;
    CreatedFlags = Characteristics;
    memset(&RootHub, 0, sizeof(RootHub));
    memset(&RootHubPdo, 0, sizeof(RootHubPdo));
    RootHubPdo.DriverObject = &Driver;
    RootHubPdo.DeviceExtension = &RootHub;
    RootHubPdo.StackSize = 1;
    RootHubPdo.Flags = DO_DEVICE_INITIALIZING;
    *DeviceObject = &RootHubPdo;
    return STATUS_SUCCESS;
}

/* The extension is gone with the device object */
VOID NTAPI IoDeleteDevice(PDEVICE_OBJECT DeviceObject)
{
    CHECK_PASSIVE("IoDeleteDevice");
    if (DeviceObject == &RootHubPdo)
    {
        HOST_CHECK_MSG(!IsPdoDeleted && !IsFdoDeleted, "the root hub is deleted %s", IsPdoDeleted ? "twice" : "after its controller");
        IsPdoDeleted = TRUE;
        memset(&RootHub, 0xDD, sizeof(RootHub));
    }
    else
    {
        HOST_CHECK(DeviceObject == &Fdo && !IsFdoDeleted);
        IsFdoDeleted = TRUE;
        memset(&Controller, 0xDD, sizeof(Controller));
    }
}

/* The interface of the root hub */
NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT Device, CONST GUID *Class, PUNICODE_STRING Reference, PUNICODE_STRING Name)
{
    static WCHAR Buffer[] = L"\\??\\hub";

    HOST_CHECK(Device == &RootHubPdo && !Reference && !memcmp(Class, &GUID_DEVINTERFACE_USB_HUB, sizeof(GUID)));
    if (!NT_SUCCESS(RegisterStatus))
        return RegisterStatus;
    Names++;
    Name->Buffer = Buffer;
    Name->Length = sizeof(Buffer) - sizeof(WCHAR);
    Name->MaximumLength = sizeof(Buffer);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoSetDeviceInterfaceState(PUNICODE_STRING Name, BOOLEAN Enable)
{
    HOST_CHECK(Names == 1);
    EnabledNames += Enable ? 1 : -1;
    Record(Enable ? "interface " : "no-interface ");
    return STATUS_SUCCESS;
}

VOID NTAPI RtlFreeUnicodeString(PUNICODE_STRING Name)
{
    Names--;
    memset(Name, 0, sizeof(*Name));
}

/* The interface leaves its name in the key of the root hub */
NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG DevInstKeyType, ACCESS_MASK DesiredAccess, PHANDLE KeyHandle)
{
    HOST_CHECK(DeviceObject == &RootHubPdo && DevInstKeyType == PLUGPLAY_REGKEY_DEVICE);
    *KeyHandle = (HANDLE)(ULONG_PTR)0x1234;
    Keys++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, ULONG TitleIndex, ULONG Type, PVOID Data, ULONG Length)
{
    HOST_CHECK(Keys == 1 && Type == REG_SZ && IsSame(ValueName->Buffer, L"SymbolicName") && IsSame(Data, L"\\??\\hub"));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    Keys--;
    return STATUS_SUCCESS;
}

/* The drivers below and above the controller */
static NTSTATUS NTAPI BusPnp(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    HOST_CHECK(Device == &Lower && Stack->MajorFunction == IRP_MJ_PNP);
    if (Stack->MinorFunction != IRP_MN_QUERY_CAPABILITIES)
        Record("lower%02x ", Stack->MinorFunction);
    SeenInformation = Irp->IoStatus.Information;
    if (LowerStatus != UNCHANGED)
        Irp->IoStatus.Status = LowerStatus;
    LowerStatus = Irp->IoStatus.Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return LowerStatus;
}

static NTSTATUS NTAPI BusPower(PDEVICE_OBJECT Device, PIRP Irp)
{
    HOST_CHECK(FALSE);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FilterPnp(PDEVICE_OBJECT Device, PIRP Irp)
{
    HOST_CHECK(Device == &Filter);
    Record("filter ");
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(&Fdo, Irp);
}

static NTSTATUS NTAPI OwnPnp(PDEVICE_OBJECT Device, PIRP Irp)
{
    HOST_CHECK(Device == &Fdo || Device == &RootHubPdo);
    return Device == &Fdo ? USBPORT_FdoPnP(Device, Irp) : USBPORT_PdoPnP(Device, Irp);
}

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG Major, PDEVICE_OBJECT DeviceObject, PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset, PKEVENT Event,
                                        PIO_STATUS_BLOCK IoStatus)
{
    HOST_CHECK(Major == IRP_MJ_PNP && DeviceObject->StackSize + 1 <= (LONG)RTL_NUMBER_OF(Built.Stack));
    IoInitializeIrp(&Built.Irp, sizeof(Built), DeviceObject->StackSize);
    Built.Irp.UserEvent = Event;
    Built.Irp.UserIosb = IoStatus;
    IoGetNextIrpStackLocation(&Built.Irp)->MajorFunction = (UCHAR)Major;
    return &Built.Irp;
}

static NTSTATUS NTAPI KeepIrp(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* The caller still has the request when the drivers below are through with it */
BOOLEAN NTAPI IoForwardIrpSynchronously(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    CHECK_PASSIVE("IoForwardIrpSynchronously");
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, KeepIrp, NULL, TRUE, TRUE, TRUE);
    HOST_CHECK(IoCallDriver(DeviceObject, Irp) != STATUS_PENDING);
    return TRUE;
}

/* The miniport */
static VOID NTAPI DisableIrq(PVOID MiniPortExtension)
{
    HOST_CHECK_MSG(Extension->Flags & USBPORT_FLAG_HC_STARTED, "the miniport is called after the controller was stopped");
    HOST_CHECK_MSG(!(Extension->MiniPortFlags & USBPORT_MPFLAG_SUSPENDED), "the registers of a suspended controller are written");
    if (!IsHeld(&Extension->MiniportInterruptsSpinLock))
        IrqUnlocked++;
    Record("irq-off ");
}

static VOID NTAPI EnableIrq(PVOID MiniPortExtension)
{
    Record("irq-on ");
}

static MPSTATUS NTAPI PortDone(PVOID MiniPortExtension, USHORT Port)
{
    return MP_STATUS_SUCCESS;
}

static VOID NTAPI GetHubData(PVOID MiniPortExtension, PVOID RootHubData)
{
    PUSBPORT_ROOT_HUB_DATA Data = RootHubData;

    Data->NumberOfPorts = PORTS;
    Data->PowerOnToPowerGood = 2;
}

static MPSTATUS NTAPI GetPortStatus(PVOID MiniPortExtension, USHORT Port, PUSB_PORT_STATUS_AND_CHANGE Status)
{
    Status->AsUlong32 = 0;
    return MP_STATUS_SUCCESS;
}

static MPSTATUS NTAPI GetHubStatus(PVOID MiniPortExtension, PUSB_HUB_STATUS_AND_CHANGE Status)
{
    Status->AsUlong32 = 0;
    return MP_STATUS_SUCCESS;
}

static VOID NTAPI McSuspend(PVOID MiniPortExtension)
{
    Record("suspend ");
}

static MPSTATUS NTAPI McResume(PVOID MiniPortExtension)
{
    Record("resume ");
    return ResumeStatus;
}

static MPSTATUS NTAPI McStart(PVOID MiniPortExtension, PUSBPORT_RESOURCES Resources)
{
    Record("start ");
    return StartStatus;
}

static VOID NTAPI McStop(PVOID MiniPortExtension, BOOLEAN DisableInterrupts)
{
    Record("stop ");
}

static VOID NTAPI McInterrupts(PVOID MiniPortExtension) {}

/* A controller that has started, and has no root hub yet */
static VOID Start(const KIND *Kind)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &Interface.Packet;
    ULONG i;

    while (BlockCount)
    {
        BlockCount--;
        munmap(Blocks[BlockCount].Pages, Blocks[BlockCount].Length + PAGE_SIZE);
    }
    StartBus(Kind->Flags, Kind->Flags & USB_MINIPORT_FLAGS_USB2 ? TOTAL_USB20_BUS_BANDWIDTH : TOTAL_USB11_BUS_BANDWIDTH);
    RemoveEntryList(&Root->DeviceHandleLink);
    memset(&RootHub, 0xCC, sizeof(RootHub));
    Interface.DriverObject = &Driver;
    Packet->MiniPortVersion = Kind->Version;
    Packet->RH_DisableIrq = DisableIrq;
    Packet->RH_EnableIrq = EnableIrq;
    Packet->RH_GetRootHubData = GetHubData;
    Packet->RH_GetPortStatus = GetPortStatus;
    Packet->RH_GetHubStatus = GetHubStatus;
    Packet->RH_SetFeaturePortPower = PortDone;
    Packet->SuspendController = McSuspend;
    Packet->ResumeController = McResume;
    Packet->StartController = McStart;
    Packet->StopController = McStop;
    Packet->EnableInterrupts = McInterrupts;
    Packet->DisableInterrupts = McInterrupts;
    Extension->RootHubPdo = NULL;
    Extension->RootHubPdoExtension = NULL;
    Extension->VendorID = 0x8086;
    Extension->DeviceID = 0x24CD;
    Extension->RevisionID = 0x31;
    Extension->MiniPortFlags = USBPORT_MPFLAG_INTERRUPTS_ENABLED;
    Extension->CommonExtension.SelfDevice = &Fdo;
    Extension->CommonExtension.LowerDevice = &Lower;
    Extension->CommonExtension.LowerPdoDevice = &LowerPdo;
    Extension->CommonExtension.DevicePowerState = PowerDeviceD0;
    Extension->CommonExtension.PnpStateFlags = USBPORT_PNP_STATE_STARTED;
    Extension->IdleLockCounter = -1;
    USBPORT_InitializeAsyncCallbacks(Extension);
    USBPORT_AllowAsyncCallbacks(Extension);
    KeInitializeEvent(&Extension->HcWakeDone, SynchronizationEvent, FALSE);
    USBPORT_StartTimer(&Fdo, 500);

    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
        Driver.MajorFunction[i] = Bus.MajorFunction[i] = FilterDriver.MajorFunction[i] = NULL;
    Driver.MajorFunction[IRP_MJ_PNP] = OwnPnp;
    Bus.MajorFunction[IRP_MJ_PNP] = BusPnp;
    Bus.MajorFunction[IRP_MJ_POWER] = BusPower;
    FilterDriver.MajorFunction[IRP_MJ_PNP] = FilterPnp;
    Lower.DriverObject = &Bus;
    Lower.StackSize = 1;
    Lower.AttachedDevice = &Fdo;
    Fdo.DriverObject = &Driver;
    Fdo.StackSize = 2;
    Fdo.Flags = DO_POWER_PAGABLE;
    Fdo.AttachedDevice = NULL;
    Filter.DriverObject = &FilterDriver;
    Filter.StackSize = 3;

    LowerStatus = STATUS_SUCCESS;
    CreateStatus = RegisterStatus = STATUS_SUCCESS;
    ResumeStatus = StartStatus = MP_STATUS_SUCCESS;
    IsFdoDeleted = IsPdoDeleted = HasCreatedPdo = FALSE;
    TakenNames = Created = IrqUnlocked = HubCallbacks = 0;
    Names = EnabledNames = Keys = 0;
    HostObjectReferences = 0;
    Calls[0] = 0;
}

static PIO_STACK_LOCATION Prepare(PDEVICE_OBJECT Device, UCHAR Minor, ULONG_PTR Information)
{
    PIO_STACK_LOCATION Stack;

    IoInitializeIrp(&Request.Irp, sizeof(Request), 4);
    Request.Irp.IoStatus.Status = UNCHANGED;
    Request.Irp.IoStatus.Information = Information;
    IoSetNextIrpStackLocation(&Request.Irp);
    Stack = IoGetCurrentIrpStackLocation(&Request.Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = Minor;
    Stack->DeviceObject = Device;
    return Stack;
}

static NTSTATUS Deliver(VOID)
{
    PDEVICE_OBJECT Device = IoGetCurrentIrpStackLocation(&Request.Irp)->DeviceObject;
    NTSTATUS Status = OwnPnp(Device, &Request.Irp);

    HOST_CHECK(IsDone(&Request));
    HOST_CHECK_MSG(Request.Irp.IoStatus.Status == Status, "the request has the status %08x, the caller gets %08x",
                   (unsigned)Request.Irp.IoStatus.Status, (unsigned)Status);
    return Status;
}

static NTSTATUS SendPnp(PDEVICE_OBJECT Device, UCHAR Minor)
{
    Prepare(Device, Minor, 0);
    return Deliver();
}

static NTSTATUS QueryRelations(PDEVICE_OBJECT Device, DEVICE_RELATION_TYPE Type, PDEVICE_RELATIONS Others)
{
    Prepare(Device, IRP_MN_QUERY_DEVICE_RELATIONS, (ULONG_PTR)Others)->Parameters.QueryDeviceRelations.Type = Type;
    return Deliver();
}

static VOID AddHub(VOID)
{
    HOST_CHECK(QueryRelations(&Fdo, BusRelations, NULL) == STATUS_SUCCESS);
    ExFreePool((PVOID)Request.Irp.IoStatus.Information);
    HostObjectReferences = 0;
    Calls[0] = 0;
}

static VOID StartHub(const KIND *Kind)
{
    Start(Kind);
    AddHub();
    HOST_CHECK(SendPnp(&RootHubPdo, IRP_MN_START_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(EnabledNames == 1 && RootHub.CommonExtension.DevicePowerState == PowerDeviceD0);
    Settle();
    Calls[0] = 0;
}

/* Its stop is the subject of another test */
static VOID StopController(VOID)
{
    USBPORT_StopControllerTimer(Extension);
    Extension->CommonExtension.PnpStateFlags &= ~USBPORT_PNP_STATE_STARTED;
}

/* The devices are gone, and all that they had */
static VOID Remove(const char *Name)
{
    HOST_CHECK(SendPnp(&RootHubPdo, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    Settle();
    StopController();
    HOST_CHECK(SendPnp(&Fdo, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK_MSG(IsPdoDeleted && IsFdoDeleted && !PoolBlocks && !Names && !EnabledNames && !Keys, "%s: %u blocks and %d names are left", Name,
                   (unsigned)PoolBlocks, (int)Names);
    HOST_CHECK(!IrqUnlocked);
}

/* A filter can have devices of its own below the controller */
static VOID TestRelations(VOID)
{
    PDEVICE_RELATIONS Others, Relations;
    ULONG Count, i, Fail;
    NTSTATUS Status;

    for (Count = 0; Count <= RTL_NUMBER_OF(Children); Count++)
    {
        Start(&Kinds[0]);
        TakenNames = Count;
        for (i = 0; i < 2; i++)
        {
            Others = NULL;
            if (Count)
            {
                Others = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(DEVICE_RELATIONS, Objects[Count]), USB_PORT_TAG);
                Others->Count = Count;
                memcpy(Others->Objects, (PDEVICE_OBJECT[]){ &Children[0], &Children[1], &Children[2] }, Count * sizeof(PDEVICE_OBJECT));
            }
            LowerStatus = UNCHANGED;
            Calls[0] = 0;
            HOST_CHECK(QueryRelations(&Fdo, BusRelations, Others) == STATUS_SUCCESS);
            CHECK_CALLS("lower07 ", "the devices of the controller");
            Relations = (PDEVICE_RELATIONS)Request.Irp.IoStatus.Information;
            HOST_CHECK(SeenInformation == (ULONG_PTR)Relations && Relations != Others);
            HOST_CHECK_MSG(Relations->Count == Count + 1 && Relations->Objects[0] == &RootHubPdo, "%u devices of a filter: %u in the list",
                           (unsigned)Count, (unsigned)Relations->Count);
            if (Relations->Count == Count + 1)
                HOST_CHECK(!Count || !memcmp(&Relations->Objects[1], (PDEVICE_OBJECT[]){ &Children[0], &Children[1], &Children[2] },
                                             Count * sizeof(PDEVICE_OBJECT)));
            HOST_CHECK(HostObjectReferences == (LONG)i + 1 && Created == 1);
            ExFreePool(Relations);
            HOST_CHECK_MSG(PoolBlocks == 1, "%u blocks instead of the callback data of the root hub", (unsigned)PoolBlocks);
        }
        HOST_CHECK(CreatedName[15] == L'0' + Count && !CreatedName[16]);
        CreatedName[15] = 0;
        HOST_CHECK(IsSame(CreatedName, L"\\Device\\USBPDO-"));
        HOST_CHECK_MSG(CreatedFlags & FILE_DEVICE_SECURE_OPEN, "names below the root hub are opened without a look at its security");
        HOST_CHECK(RootHub.FdoDevice == &Fdo && RootHub.CommonExtension.IsPDO && RootHub.CommonExtension.SelfDevice == &RootHubPdo);
        HOST_CHECK(RootHubPdo.StackSize == Fdo.StackSize && (RootHubPdo.Flags & DO_POWER_PAGABLE) && !(RootHubPdo.Flags & DO_DEVICE_INITIALIZING));
    }

    /* A controller that has not started has its root hub too */
    Start(&Kinds[0]);
    Extension->CommonExtension.PnpStateFlags = 0;
    HOST_CHECK(QueryRelations(&Fdo, BusRelations, NULL) == STATUS_SUCCESS);
    Relations = (PDEVICE_RELATIONS)Request.Irp.IoStatus.Information;
    HOST_CHECK_MSG(Relations && Relations->Count == 1, "%u devices of a stopped controller", Relations ? (unsigned)Relations->Count : 0);

    /* The list of the filter stays as it was, and the drivers below do not see a list without the root hub */
    for (Fail = 0; Fail < 10; Fail++)
    {
        Start(&Kinds[0]);
        Others = ExAllocatePoolWithTag(PagedPool, sizeof(*Others), USB_PORT_TAG);
        Others->Count = 1;
        Others->Objects[0] = &Children[0];
        if (Fail)
            HostPoolFailAfter = Fail - 1;
        else
            CreateStatus = STATUS_INSUFFICIENT_RESOURCES;
        Status = QueryRelations(&Fdo, BusRelations, Others);
        if (Fail && HostPoolFailAfter >= 0)
            break;
        HostPoolFailAfter = -1;
        HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "failure %u: status %08x", (unsigned)Fail, (unsigned)Status);
        CHECK_CALLS("", "a list that was not made");
        HOST_CHECK(Request.Irp.IoStatus.Information == (ULONG_PTR)Others && Others->Count == 1 && Others->Objects[0] == &Children[0]);
        HOST_CHECK(!HostObjectReferences);
    }
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(Fail == 3, "%u failures", (unsigned)Fail);

    /* Other relations are not for this driver */
    for (i = EjectionRelations; i <= TransportRelations; i++)
    {
        Start(&Kinds[0]);
        LowerStatus = UNCHANGED;
        HOST_CHECK(QueryRelations(&Fdo, i, NULL) == UNCHANGED && !Request.Irp.IoStatus.Information && !Created);
        CHECK_CALLS("lower07 ", "other relations");
    }
}

static NTSTATUS QueryId(BUS_QUERY_ID_TYPE Type)
{
    Prepare(&RootHubPdo, IRP_MN_QUERY_ID, 0x55)->Parameters.QueryId.IdType = Type;
    return Deliver();
}

static VOID TestIds(VOID)
{
    PVOID Ids;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Kinds); i++)
    {
        Start(&Kinds[i]);
        AddHub();
        HOST_CHECK(QueryId(BusQueryDeviceID) == STATUS_SUCCESS);
        Ids = (PVOID)Request.Irp.IoStatus.Information;
        HOST_CHECK_MSG(IsSame(Ids, Kinds[i].Id), "controller %u has another device ID", (unsigned)i);
        ExFreePool(Ids);

        HOST_CHECK(QueryId(BusQueryHardwareIDs) == STATUS_SUCCESS);
        Ids = (PVOID)Request.Irp.IoStatus.Information;
        HOST_CHECK_MSG(!memcmp(Ids, Kinds[i].Ids, Kinds[i].IdsLength), "controller %u has other hardware IDs", (unsigned)i);
        ExFreePool(Ids);

        HOST_CHECK(QueryId(BusQueryCompatibleIDs) == STATUS_SUCCESS && !Request.Irp.IoStatus.Information);
        HOST_CHECK(QueryId(BusQueryInstanceID) == STATUS_SUCCESS && !Request.Irp.IoStatus.Information);
        HOST_CHECK(QueryId(BusQueryDeviceSerialNumber) == UNCHANGED && Request.Irp.IoStatus.Information == 0x55);
        HOST_CHECK(QueryId(BusQueryContainerID) == UNCHANGED && Request.Irp.IoStatus.Information == 0x55);

        HostPoolFailAfter = 0;
        HOST_CHECK(QueryId(BusQueryDeviceID) == STATUS_INSUFFICIENT_RESOURCES && !Request.Irp.IoStatus.Information);
        HostPoolFailAfter = 0;
        HOST_CHECK(QueryId(BusQueryHardwareIDs) == STATUS_INSUFFICIENT_RESOURCES && !Request.Irp.IoStatus.Information);
        HostPoolFailAfter = -1;
        HOST_CHECK(PoolBlocks == 1);
    }
}

/* What the root hub answers without being started, and what it leaves alone */
static VOID TestAnswers(VOID)
{
    static const struct
    {
        UCHAR Minor;
        NTSTATUS Status;
    } Statuses[] =
    {
        { IRP_MN_QUERY_STOP_DEVICE, STATUS_SUCCESS }, { IRP_MN_CANCEL_STOP_DEVICE, STATUS_SUCCESS }, { IRP_MN_QUERY_REMOVE_DEVICE, STATUS_SUCCESS },
        { IRP_MN_CANCEL_REMOVE_DEVICE, STATUS_SUCCESS }, { IRP_MN_QUERY_PNP_DEVICE_STATE, STATUS_SUCCESS }, { IRP_MN_STOP_DEVICE, STATUS_SUCCESS },
        { IRP_MN_READ_CONFIG, STATUS_NOT_SUPPORTED }, { IRP_MN_WRITE_CONFIG, STATUS_NOT_SUPPORTED }, { IRP_MN_EJECT, STATUS_NOT_SUPPORTED },
        { IRP_MN_SET_LOCK, STATUS_NOT_SUPPORTED }, { IRP_MN_QUERY_RESOURCES, UNCHANGED }, { IRP_MN_QUERY_RESOURCE_REQUIREMENTS, UNCHANGED },
        { IRP_MN_FILTER_RESOURCE_REQUIREMENTS, UNCHANGED }, { IRP_MN_QUERY_DEVICE_TEXT, UNCHANGED }, { 0x30, UNCHANGED },
    };
    DEVICE_CAPABILITIES Capabilities;
    PPNP_BUS_INFORMATION Information;
    PDEVICE_RELATIONS Relations;
    ULONG i;

    Start(&Kinds[1]);
    AddHub();
    for (i = 0; i < RTL_NUMBER_OF(Statuses); i++)
        HOST_CHECK_MSG(SendPnp(&RootHubPdo, Statuses[i].Minor) == Statuses[i].Status, "request %02x: status %08x", Statuses[i].Minor,
                       (unsigned)Request.Irp.IoStatus.Status);
    CHECK_CALLS("", "requests of the root hub");

    memset(&Capabilities, 0xCC, sizeof(Capabilities));
    memset(&RootHub.Capabilities, 0x5A, sizeof(RootHub.Capabilities));
    Prepare(&RootHubPdo, IRP_MN_QUERY_CAPABILITIES, 0)->Parameters.DeviceCapabilities.Capabilities = &Capabilities;
    HOST_CHECK(Deliver() == STATUS_SUCCESS && !memcmp(&Capabilities, &RootHub.Capabilities, sizeof(Capabilities)));

    HOST_CHECK(SendPnp(&RootHubPdo, IRP_MN_QUERY_BUS_INFORMATION) == STATUS_SUCCESS);
    Information = (PPNP_BUS_INFORMATION)Request.Irp.IoStatus.Information;
    HOST_CHECK(!memcmp(&Information->BusTypeGuid, &GUID_BUS_TYPE_USB, sizeof(GUID)) && Information->LegacyBusType == PNPBus && !Information->BusNumber);
    ExFreePool(Information);

    HOST_CHECK(QueryRelations(&RootHubPdo, TargetDeviceRelation, NULL) == STATUS_SUCCESS);
    Relations = (PDEVICE_RELATIONS)Request.Irp.IoStatus.Information;
    HOST_CHECK(Relations->Count == 1 && Relations->Objects[0] == &RootHubPdo && HostObjectReferences == 1);
    ExFreePool(Relations);
    HostObjectReferences = 0;
    HOST_CHECK(QueryRelations(&RootHubPdo, BusRelations, NULL) == UNCHANGED && !Request.Irp.IoStatus.Information);

    HostPoolFailAfter = 0;
    HOST_CHECK(QueryRelations(&RootHubPdo, TargetDeviceRelation, NULL) == STATUS_INSUFFICIENT_RESOURCES && !HostObjectReferences);
    HostPoolFailAfter = 0;
    HOST_CHECK(SendPnp(&RootHubPdo, IRP_MN_QUERY_BUS_INFORMATION) == STATUS_INSUFFICIENT_RESOURCES);
    HostPoolFailAfter = -1;
    HOST_CHECK(PoolBlocks == 1);

    /* The controller passes everything on */
    for (i = 0; i < RTL_NUMBER_OF(Statuses); i++)
    {
        if (Statuses[i].Minor == IRP_MN_STOP_DEVICE)
            continue;
        Calls[0] = 0;
        LowerStatus = UNCHANGED;
        SendPnp(&Fdo, Statuses[i].Minor);
        HOST_CHECK_MSG(strstr(Calls, "lower"), "request %02x does not reach the bus driver", Statuses[i].Minor);
    }
}

static NTSTATUS NotifyUsage(PDEVICE_OBJECT Device, DEVICE_USAGE_NOTIFICATION_TYPE Type, BOOLEAN InPath)
{
    PIO_STACK_LOCATION Stack = Prepare(Device, IRP_MN_DEVICE_USAGE_NOTIFICATION, 0);

    Stack->Parameters.UsageNotification.Type = Type;
    Stack->Parameters.UsageNotification.InPath = InPath;
    return Deliver();
}

/* A device below a paging file, a hibernation file or a dump file keeps its power, however many files there are */
static VOID TestUsage(VOID)
{
    static const BOOLEAN Steps[] = { TRUE, TRUE, FALSE, TRUE, FALSE, FALSE };
    ULONG Type, i, Uses, IsHub;
    BOOLEAN IsCounted, IsPagable;
    PDEVICE_OBJECT Device;

    for (IsHub = 0; IsHub < 2; IsHub++)
    {
        Device = IsHub ? &RootHubPdo : &Fdo;
        for (Type = DeviceUsageTypeUndefined; Type <= DeviceUsageTypeGuestAssigned; Type++)
        {
            Start(&Kinds[2]);
            AddHub();
            Fdo.AttachedDevice = IsHub ? &Filter : NULL;
            IsCounted = Type == DeviceUsageTypePaging || Type == DeviceUsageTypeHibernation || Type == DeviceUsageTypeDumpFile;
            for (i = 0, Uses = 0; i < RTL_NUMBER_OF(Steps); i++)
            {
                /* A file that a driver below cannot have does not count */
                Calls[0] = 0;
                LowerStatus = STATUS_DEVICE_NOT_READY;
                HOST_CHECK(NotifyUsage(Device, Type, Steps[i]) == STATUS_DEVICE_NOT_READY);
                CHECK_CALLS(IsHub ? "filter lower16 " : "lower16 ", "a use that is refused");
                LowerStatus = STATUS_SUCCESS;
                HOST_CHECK(NotifyUsage(Device, Type, Steps[i]) == STATUS_SUCCESS);
                Uses += Steps[i] ? 1 : -1;
                IsPagable = !IsCounted || !Uses;
                HOST_CHECK_MSG(!!(Fdo.Flags & DO_POWER_PAGABLE) == IsPagable, "type %u, step %u: the controller %s its power for %u files",
                               (unsigned)Type, (unsigned)i, IsPagable ? "keeps" : "does not keep", (unsigned)Uses);
                if (IsHub)
                    HOST_CHECK_MSG(!!(RootHubPdo.Flags & DO_POWER_PAGABLE) == IsPagable, "type %u, step %u: the root hub %s its power for %u files",
                                   (unsigned)Type, (unsigned)i, IsPagable ? "keeps" : "does not keep", (unsigned)Uses);
                HOST_CHECK(Extension->HibernationPathCount == (Type == DeviceUsageTypeHibernation ? (LONG)Uses : 0));
            }
            HOST_CHECK(!HostObjectReferences);
        }
    }
}

static VOID NTAPI HubStarted(PVOID Context)
{
    HOST_CHECK(Context == &HubCallbacks && !HeldCount);
    HubCallbacks++;
    Record("callback ");
}

/* The device manager disables the root hub and enables it again. The controller goes on all the time */
static VOID TestHubAgain(VOID)
{
    ULONG i, Pass;

    for (i = 0; i < RTL_NUMBER_OF(Kinds); i++)
    {
        StartHub(&Kinds[i]);
        for (Pass = 0; Pass < 3; Pass++)
        {
            Calls[0] = 0;
            HOST_CHECK_MSG(USBPORT_BusNotifyRootHubStart(&RootHubPdo, &HubCallbacks, HubStarted) == STATUS_SUCCESS,
                           "controller %u, start %u: the hub driver cannot wait for the root hub", (unsigned)i, (unsigned)Pass);
            HOST_CHECK(HubCallbacks == Pass);
            HOST_CHECK(SendPnp(&RootHubPdo, Pass == 1 ? IRP_MN_STOP_DEVICE : Pass == 2 ? IRP_MN_SURPRISE_REMOVAL : IRP_MN_REMOVE_DEVICE) ==
                       STATUS_SUCCESS);
            HOST_CHECK_MSG(HubCallbacks == Pass + 1, "controller %u, stop %u: the hub driver waits for ever", (unsigned)i, (unsigned)Pass);
            CHECK_CALLS("callback no-interface irq-off ", "a root hub that stops");
            HOST_CHECK_MSG(HostTimerSet(&Extension->TimerObject), "controller %u, stop %u: the timer of the controller ends", (unsigned)i,
                           (unsigned)Pass);
            HOST_CHECK(!RootHub.RootHubDescriptors && !EnabledNames && !Names && !RootHub.ConfigurationValue);
            HOST_CHECK(RootHub.CommonExtension.DevicePowerState == PowerDeviceD3 && !IsPdoDeleted);
            Settle();
            HOST_CHECK(IsListEmpty(&Extension->EndpointList) && IsListEmpty(&Extension->DeviceHandleList));

            /* A second removal finds nothing to do */
            Calls[0] = 0;
            HOST_CHECK(SendPnp(&RootHubPdo, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
            CHECK_CALLS("", "a root hub that is removed again");

            HOST_CHECK(SendPnp(&RootHubPdo, IRP_MN_START_DEVICE) == STATUS_SUCCESS);
            HOST_CHECK(EnabledNames == 1 && RootHub.RootHubDescriptors && RootHub.RootHubDescriptors->Descriptor.bNumberOfPorts == PORTS);
            HOST_CHECK(RootHub.CommonExtension.DevicePowerState == PowerDeviceD0 && Root->IsRootHub);
            Settle();
        }
        Remove("a root hub that was disabled");
    }

    /* The root hub works without its interface */
    Start(&Kinds[0]);
    AddHub();
    RegisterStatus = STATUS_INVALID_DEVICE_REQUEST;
    HOST_CHECK(SendPnp(&RootHubPdo, IRP_MN_START_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(RootHub.CommonExtension.DevicePowerState == PowerDeviceD0 && RootHub.RootHubDescriptors);
    Remove("a root hub without an interface");

    /* A root hub that does not start leaves nothing */
    Start(&Kinds[0]);
    AddHub();
    HostPoolFailAfter = 0;
    HOST_CHECK(SendPnp(&RootHubPdo, IRP_MN_START_DEVICE) == STATUS_INSUFFICIENT_RESOURCES);
    HostPoolFailAfter = -1;
    CHECK_CALLS("", "a root hub that does not start");
    HOST_CHECK(!RootHub.RootHubDescriptors && !Names);
    Remove("a root hub that did not start");
}

/* The root hub is stopped while it sleeps, and while it waits for a device that wakes it up */
static VOID TestHubAsleep(VOID)
{
    PIO_STACK_LOCATION Stack;

    StartHub(&Kinds[1]);
    USBPORT_SuspendController(&Fdo);
    CHECK_CALLS("suspend ", "a suspend");

    IoInitializeIrp(&Wake.Irp, sizeof(Wake), 2);
    IoSetNextIrpStackLocation(&Wake.Irp);
    Stack = IoGetCurrentIrpStackLocation(&Wake.Irp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_WAIT_WAKE;
    Stack->DeviceObject = &RootHubPdo;
    HOST_CHECK(USBPORT_PdoPower(&RootHubPdo, &Wake.Irp) == STATUS_PENDING);

    HOST_CHECK(SendPnp(&RootHubPdo, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    CHECK_CALLS("no-interface resume irq-off ", "a root hub that is stopped while it sleeps");
    HOST_CHECK_MSG(IsDone(&Wake) && Wake.Irp.IoStatus.Status == STATUS_CANCELLED, "a request that waits for a device outlives its root hub");
    HOST_CHECK(!(Extension->Flags & USBPORT_FLAG_HC_SUSPEND) && HostTimerSet(&Extension->TimerObject));
    Settle();
    Calls[0] = 0;
    if (IsDone(&Wake))
        Remove("a root hub that slept");
}

/* The controller can be stopped before its root hub: its registers are not mapped any more */
static VOID TestHubLast(VOID)
{
    StartHub(&Kinds[1]);
    Extension->Flags &= ~USBPORT_FLAG_HC_STARTED;
    HOST_CHECK(SendPnp(&RootHubPdo, IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS);
    CHECK_CALLS("no-interface ", "a root hub whose controller has gone");
    Remove("a root hub whose controller has gone");
}

static VOID TestRemove(VOID)
{
    StartHub(&Kinds[0]);
    HOST_CHECK(SendPnp(&RootHubPdo, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    Settle();
    StopController();
    Calls[0] = 0;
    LowerStatus = UNCHANGED;
    HOST_CHECK(SendPnp(&Fdo, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    CHECK_CALLS("lower02 ", "the removal of a controller");
    HOST_CHECK(IsFdoDeleted && IsPdoDeleted && !PoolBlocks && !Lower.AttachedDevice);

    /* No root hub was ever asked for */
    Start(&Kinds[0]);
    StopController();
    HOST_CHECK(SendPnp(&Fdo, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(IsFdoDeleted && !IsPdoDeleted && !PoolBlocks);
}

/* The PnP manager asks why it was called, and removes a controller that does not work */
static VOID TestState(VOID)
{
    ULONG IsFailing;

    for (IsFailing = 0; IsFailing < 2; IsFailing++)
    {
        StartHub(&Kinds[1]);
        LowerStatus = UNCHANGED;
        Prepare(&Fdo, IRP_MN_QUERY_PNP_DEVICE_STATE, PNP_DEVICE_NOT_DISABLEABLE);
        HOST_CHECK(Deliver() == UNCHANGED && Request.Irp.IoStatus.Information == PNP_DEVICE_NOT_DISABLEABLE);

        USBPORT_SuspendController(&Fdo);
        ResumeStatus = MP_STATUS_HW_ERROR;
        StartStatus = IsFailing ? MP_STATUS_HW_ERROR : MP_STATUS_SUCCESS;
        USBPORT_ResumeController(&Fdo);
        CHECK_CALLS("lower14 suspend resume stop start ", "a restart");

        LowerStatus = UNCHANGED;
        Prepare(&Fdo, IRP_MN_QUERY_PNP_DEVICE_STATE, PNP_DEVICE_NOT_DISABLEABLE);
        HOST_CHECK(Deliver() == (IsFailing ? STATUS_SUCCESS : UNCHANGED));
        HOST_CHECK_MSG(Request.Irp.IoStatus.Information == (PNP_DEVICE_NOT_DISABLEABLE | (IsFailing ? PNP_DEVICE_FAILED : 0)),
                       "a controller that %s: state %x", IsFailing ? "does not work any more" : "works again",
                       (unsigned)Request.Irp.IoStatus.Information);
    }
}

int main(int argc, char **argv)
{
    static VOID (*const Tests[])(VOID) = { TestRelations, TestIds, TestAnswers, TestUsage, TestHubAgain, TestHubAsleep, TestHubLast, TestRemove,
                                           TestState };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
        if (argc < 2 || (ULONG)atoi(argv[1]) == i)
            Tests[i]();
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
