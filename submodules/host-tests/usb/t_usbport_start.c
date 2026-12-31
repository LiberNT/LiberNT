/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start and stop of a USB host controller: resources, options, interrupts, names, and every failure on the way
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"
#include "usbport_pnp.h"
#include "drivers/usb/usbport/fdostart.c"
#include <stdlib.h>
#include <wchar.h>

#define PCI_COMMAND 4
#define NO_FAILURE  1000
#define MEMORY_FLAGS (USB_MINIPORT_FLAGS_INTERRUPT | USB_MINIPORT_FLAGS_MEMORY_IO)
#define PORT_FLAGS   (USB_MINIPORT_FLAGS_INTERRUPT | USB_MINIPORT_FLAGS_PORT_IO)

typedef struct
{
    IRP Irp;
    IO_STACK_LOCATION Stack[4];
} PACKET;

typedef struct
{
    CM_RESOURCE_LIST List;
    CM_PARTIAL_RESOURCE_DESCRIPTOR More[7];
} RESOURCES;

static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static DEVICE_OBJECT Lower;
static DRIVER_OBJECT Driver, Bus;
static PACKET Request, Built, Allocated;
static RESOURCES Translated;

/* What the start holds. All of it is 0 when the controller has been stopped */
static LONG Mappings, Interrupts, Keys, Threads, Links, EnabledNames, Names, BusReferences, Adapters, AllocatedIrps;

/* The calls that can fail do so one after the other */
static LONG FailAfter;
static const char *Failed;

/* The controller and its bus */
static PCI_COMMON_CONFIG Config;
static UCHAR Registers[0x100];
static BOOLEAN HasPci, HasUsb2;
static USHORT PresentSize;
static ULONG PresentQueries;
static DEVICE_DESCRIPTION Description;
static ULONG Alignment, AddressWidth;
static MPSTATUS StartStatus;
static UCHAR LegacySupport;
static USBPORT_RESOURCES Seen; /* what the miniport was started with */

/* The interrupt */
static BOOLEAN HasMessages, IsLine;
static struct
{
    IO_INTERRUPT_MESSAGE_INFO Info;
    IO_INTERRUPT_MESSAGE_INFO_ENTRY More[3];
} Messages;
static ULONG LineObject;
#define Line ((PKINTERRUPT)&LineObject)
static ULONG LineVector;
static KIRQL LineLevel;
static BOOLEAN LineShared;
static KINTERRUPT_MODE LineMode;

/* The registry */
typedef enum { HardwareKey, SoftwareKey, ServicesKey } KEY;
typedef struct
{
    KEY Key;
    const WCHAR *Name;
    ULONG Type, Value;
} VALUE;
static VALUE Values[16];
static ULONG ValueCount;
static WCHAR SymbolicName[64], LinkName[64], LinkTarget[64];
static NTSTATUS RegisterStatus, EnableStatus;

static BOOLEAN Fails(const char *Name)
{
    if (FailAfter < 0 || FailAfter-- != 0)
        return FALSE;
    Failed = Name;
    return TRUE;
}

static BOOLEAN IsSame(const WCHAR *Left, const WCHAR *Right)
{
    while (*Left && *Left == *Right)
        Left++, Right++;
    return *Left == *Right;
}

static VALUE *FindValue(KEY Key, const WCHAR *Name)
{
    ULONG i;

    for (i = 0; i < ValueCount; i++)
        if (Values[i].Key == Key && IsSame(Values[i].Name, Name))
            return &Values[i];
    return NULL;
}

static VOID SetValue(KEY Key, const WCHAR *Name, ULONG Type, ULONG Value)
{
    VALUE *Entry = FindValue(Key, Name);

    if (!Entry)
        Entry = &Values[ValueCount++];
    Entry->Key = Key;
    Entry->Name = Name;
    Entry->Type = Type;
    Entry->Value = Value;
}

NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG DevInstKeyType, ACCESS_MASK DesiredAccess, PHANDLE KeyHandle)
{
    HOST_CHECK(DeviceObject == &Lower && KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount);
    *KeyHandle = (HANDLE)(ULONG_PTR)(DevInstKeyType == PLUGPLAY_REGKEY_DRIVER ? SoftwareKey : HardwareKey);
    Keys++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, KEY_VALUE_INFORMATION_CLASS Class, PVOID Information, ULONG Length,
                               PULONG ResultLength)
{
    PKEY_VALUE_FULL_INFORMATION Full = Information;
    VALUE *Entry = FindValue((KEY)(ULONG_PTR)KeyHandle, ValueName->Buffer);

    if (!Entry)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    HOST_CHECK(Class == KeyValueFullInformation && Length >= sizeof(*Full) + ValueName->Length + sizeof(ULONG));
    memset(Full, 0, sizeof(*Full));
    Full->Type = Entry->Type;
    Full->DataOffset = (ULONG)((sizeof(*Full) + ValueName->Length + 3) & ~3);
    Full->DataLength = sizeof(ULONG);
    memcpy((PUCHAR)Full + Full->DataOffset, &Entry->Value, sizeof(ULONG));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, ULONG TitleIndex, ULONG Type, PVOID Data, ULONG Length)
{
    static const WCHAR LegacyBios[] = L"DetectedLegacyBIOS";

    if (IsSame(ValueName->Buffer, L"SymbolicName"))
    {
        HOST_CHECK((ULONG_PTR)KeyHandle == HardwareKey && Type == REG_SZ && Length <= sizeof(SymbolicName));
        memcpy(SymbolicName, Data, Length);
    }
    else if (IsSame(ValueName->Buffer, LegacyBios))
    {
        HOST_CHECK((ULONG_PTR)KeyHandle == HardwareKey && Type == REG_DWORD && Length == sizeof(ULONG));
        SetValue(HardwareKey, LegacyBios, Type, *(PULONG)Data);
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE Table, PVOID Context, PVOID Environment)
{
    NTSTATUS Status = STATUS_SUCCESS;
    VALUE *Entry;

    HOST_CHECK(RelativeTo == RTL_REGISTRY_SERVICES && IsSame(Path, L"usb"));
    for (; NT_SUCCESS(Status) && Table->Name; Table++)
    {
        Entry = FindValue(ServicesKey, Table->Name);
        if (Entry)
            Status = Table->QueryRoutine((PWSTR)Table->Name, Entry->Type, &Entry->Value, sizeof(ULONG), Context, Table->EntryContext);
        else if (Table->DefaultType != REG_NONE)
            Status = Table->QueryRoutine((PWSTR)Table->Name, Table->DefaultType, Table->DefaultData, Table->DefaultLength, Context, Table->EntryContext);
    }
    return Status;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    if (Handle == (HANDLE)(ULONG_PTR)0x1234)
        Threads--;
    else
        Keys--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PsCreateSystemThread(PHANDLE ThreadHandle, ULONG Access, POBJECT_ATTRIBUTES Attributes, HANDLE Process, PCLIENT_ID ClientId,
                                    PKSTART_ROUTINE Routine, PVOID Context)
{
    HOST_CHECK(Context == &Fdo);
    if (Fails("the worker thread"))
        return STATUS_NO_MEMORY;
    *ThreadHandle = (HANDLE)(ULONG_PTR)0x1234;
    Threads++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER TimeOut)
{
    HOST_CHECK(Extension->Flags & USBPORT_FLAG_WORKER_THREAD_EXIT);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    CHECK_PASSIVE("KeWaitForSingleObject");
    HOST_CHECK_MSG(((PRKEVENT)Object)->Header.SignalState == 1, "a wait that never ends");
    return STATUS_SUCCESS;
}

static VOID SetEvent(PRKEVENT Event)
{
    Event->Header.SignalState = 1;
}

VOID NTAPI KeFlushQueuedDpcs(VOID)
{
    CHECK_PASSIVE("KeFlushQueuedDpcs");
}

NTSTATUS NTAPI IoCsqInitialize(PIO_CSQ Csq, PIO_CSQ_INSERT_IRP Insert, PIO_CSQ_REMOVE_IRP Remove, PIO_CSQ_PEEK_NEXT_IRP Peek,
                               PIO_CSQ_ACQUIRE_LOCK Acquire, PIO_CSQ_RELEASE_LOCK Release, PIO_CSQ_COMPLETE_CANCELED_IRP Cancel)
{
    HOST_CHECK(Csq == &Extension->IdleIoCsq);
    return STATUS_SUCCESS;
}

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG Major, PDEVICE_OBJECT DeviceObject, PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset, PKEVENT Event,
                                        PIO_STATUS_BLOCK IoStatus)
{
    HOST_CHECK(DeviceObject == &Fdo && Major == IRP_MJ_PNP);
    if (Fails("a request to the bus"))
        return NULL;
    IoInitializeIrp(&Built.Irp, sizeof(Built), 4);
    Built.Irp.UserEvent = Event;
    Built.Irp.UserIosb = IoStatus;
    IoGetNextIrpStackLocation(&Built.Irp)->MajorFunction = (UCHAR)Major;
    return &Built.Irp;
}

PIRP NTAPI IoAllocateIrp(CCHAR StackSize, BOOLEAN ChargeQuota)
{
    HOST_CHECK(StackSize <= 4);
    if (Fails("the request for the capabilities"))
        return NULL;
    HOST_CHECK(!AllocatedIrps);
    AllocatedIrps++;
    IoInitializeIrp(&Allocated.Irp, sizeof(Allocated), StackSize);
    return &Allocated.Irp;
}

VOID NTAPI IoFreeIrp(PIRP Irp)
{
    HOST_CHECK(Irp == &Allocated.Irp && AllocatedIrps == 1);
    AllocatedIrps--;
}

NTSTATUS NTAPI IoGetDeviceProperty(PDEVICE_OBJECT DeviceObject, DEVICE_REGISTRY_PROPERTY Property, ULONG Length, PVOID Buffer, PULONG ResultLength)
{
    HOST_CHECK(DeviceObject == &Lower && Property == DevicePropertyBusNumber && Length == sizeof(ULONG));
    if (Fails("the number of the bus"))
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *(PULONG)Buffer = 3;
    return STATUS_SUCCESS;
}

/* The bus */
static ULONG NTAPI GetBusData(PVOID Context, ULONG DataType, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(Context == &Bus && Offset + Length <= sizeof(Config));
    memcpy(Buffer, (PUCHAR)&Config + Offset, Length);
    return Length;
}

static ULONG NTAPI SetBusData(PVOID Context, ULONG DataType, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(Context == &Bus && Offset == PCI_COMMAND && Length == sizeof(USHORT));
    if ((*(PUSHORT)Buffer ^ Config.Command) & PCI_DISABLE_LEVEL_INTERRUPT)
        Record(*(PUSHORT)Buffer & PCI_DISABLE_LEVEL_INTERRUPT ? "line-off " : "line-on ");
    memcpy((PUCHAR)&Config + Offset, Buffer, Length);
    return Length;
}

static VOID NTAPI DereferenceBus(PVOID Context)
{
    HOST_CHECK(Context == &Bus);
    BusReferences--;
}

static BOOLEAN NTAPI IsPresent(PVOID Context, PPCI_DEVICE_PRESENCE_PARAMETERS Parameters)
{
    HOST_CHECK(Context == &Bus && Parameters->Size == sizeof(*Parameters) && Parameters->ProgIf == PCI_INTERFACE_USB_ID_EHCI);
    HOST_CHECK(Parameters->BaseClass == PCI_CLASS_SERIAL_BUS_CTLR && Parameters->SubClass == PCI_SUBCLASS_SB_USB);
    HOST_CHECK(Parameters->Flags == (PCI_USE_LOCAL_BUS | PCI_USE_LOCAL_DEVICE | PCI_USE_CLASS_SUBCLASS | PCI_USE_PROGIF));
    return HasUsb2;
}

static NTSTATUS AnswerInterface(PIO_STACK_LOCATION Stack)
{
    if (!HasPci)
        return STATUS_NOT_SUPPORTED;
    if (!memcmp(Stack->Parameters.QueryInterface.InterfaceType, &GUID_BUS_INTERFACE_STANDARD, sizeof(GUID)))
    {
        PBUS_INTERFACE_STANDARD Standard = (PBUS_INTERFACE_STANDARD)Stack->Parameters.QueryInterface.Interface;

        HOST_CHECK(Stack->Parameters.QueryInterface.Size == sizeof(*Standard) && Stack->Parameters.QueryInterface.Version == 1);
        Standard->Size = sizeof(*Standard);
        Standard->Context = &Bus;
        Standard->InterfaceDereference = DereferenceBus;
        Standard->GetBusData = GetBusData;
        Standard->SetBusData = SetBusData;
    }
    else
    {
        PPCI_DEVICE_PRESENT_INTERFACE Present = (PPCI_DEVICE_PRESENT_INTERFACE)Stack->Parameters.QueryInterface.Interface;

        HOST_CHECK(!memcmp(Stack->Parameters.QueryInterface.InterfaceType, &GUID_PCI_DEVICE_PRESENT_INTERFACE, sizeof(GUID)));
        PresentQueries++;
        Present->Size = PresentSize;
        Present->Context = &Bus;
        Present->InterfaceDereference = DereferenceBus;
        Present->IsDevicePresentEx = PresentSize < sizeof(*Present) ? NULL : IsPresent;
    }
    BusReferences++;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI BusPnp(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_SUCCESS;

    HOST_CHECK(Device == &Lower);
    if (Stack->MinorFunction == IRP_MN_QUERY_INTERFACE)
    {
        Status = AnswerInterface(Stack);
    }
    else if (Stack->MinorFunction == IRP_MN_QUERY_CAPABILITIES)
    {
        PDEVICE_CAPABILITIES Capabilities = Stack->Parameters.DeviceCapabilities.Capabilities;

        HOST_CHECK(Irp->IoStatus.Status == STATUS_NOT_SUPPORTED && Capabilities->Size == sizeof(*Capabilities) && Capabilities->Version == 1);
        HOST_CHECK(Capabilities->Address == MAXULONG && Capabilities->UINumber == MAXULONG);
        Capabilities->Address = 0x1D0007;
        Status = Fails("the capabilities") ? STATUS_IO_DEVICE_ERROR : STATUS_SUCCESS;
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

/* The memory and the interrupt of the controller */
PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Length, MEMORY_CACHING_TYPE Type)
{
    HOST_CHECK(Type == MmNonCached);
    if (Fails("the registers"))
        return NULL;
    Mappings++;
    return Registers;
}

VOID NTAPI MmUnmapIoSpace(PVOID Address, SIZE_T Length)
{
    HOST_CHECK(Address == Registers && Length == Extension->UsbPortResources.IoSpaceLength);
    Mappings--;
}

static ULONG NTAPI GetAlignment(PDMA_ADAPTER DmaAdapter)
{
    return Alignment;
}

static NTSTATUS NTAPI GetAdapterInfo(PDMA_ADAPTER DmaAdapter, PDMA_ADAPTER_INFO Information)
{
    HOST_CHECK(Information->Version == DMA_ADAPTER_INFO_VERSION1);
    Information->V1.DmaAddressWidth = AddressWidth;
    return AddressWidth ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;
}

static VOID NTAPI PutAdapter(PDMA_ADAPTER DmaAdapter)
{
    HOST_CHECK(DmaAdapter == &Adapter && !Buffers);
    Adapters--;
}

PDMA_ADAPTER NTAPI IoGetDmaAdapter(PDEVICE_OBJECT Device, PDEVICE_DESCRIPTION DeviceDescription, PULONG Registers)
{
    HOST_CHECK(Device == &Lower);
    Description = *DeviceDescription;
    if (Fails("the DMA adapter"))
        return NULL;
    Adapters++;
    *Registers = 64;
    return &Adapter;
}

NTSTATUS NTAPI IoConnectInterrupt(PKINTERRUPT *Object, PKSERVICE_ROUTINE Routine, PVOID Context, PKSPIN_LOCK Lock, ULONG Vector, KIRQL Irql,
                                  KIRQL SynchronizeIrql, KINTERRUPT_MODE Mode, BOOLEAN Share, KAFFINITY Affinity, BOOLEAN FloatingSave)
{
    HOST_CHECK(Routine == USBPORT_InterruptService && Context == &Fdo && !Lock && SynchronizeIrql == Irql && Affinity == 5 && !FloatingSave);
    if (Fails("the interrupt"))
        return STATUS_INVALID_PARAMETER;
    LineVector = Vector;
    LineLevel = Irql;
    LineShared = Share;
    LineMode = Mode;
    *Object = Line;
    Interrupts++;
    Record("line ");
    return STATUS_SUCCESS;
}

VOID NTAPI IoDisconnectInterrupt(PKINTERRUPT Object)
{
    HOST_CHECK(Object == Line);
    Interrupts--;
}

NTSTATUS NTAPI IoConnectInterruptEx(PIO_CONNECT_INTERRUPT_PARAMETERS Parameters)
{
    HOST_CHECK(Parameters->Version == CONNECT_MESSAGE_BASED && Parameters->MessageBased.PhysicalDeviceObject == &Lower);
    HOST_CHECK(Parameters->MessageBased.MessageServiceRoutine == USBPORT_MessageInterruptService && Parameters->MessageBased.ServiceContext == &Fdo);
    HOST_CHECK(Parameters->MessageBased.FallBackServiceRoutine == USBPORT_InterruptService && Parameters->MessageBased.SynchronizeIrql == 7);
    if (!HasMessages)
        return STATUS_NOT_SUPPORTED;
    Interrupts++;
    if (IsLine)
    {
        Parameters->Version = CONNECT_LINE_BASED;
        *(PKINTERRUPT *)Parameters->MessageBased.ConnectionContext.InterruptObject = Line;
        Record("fallback ");
        return STATUS_SUCCESS;
    }
    Messages.Info.MessageCount = 2;
    Messages.Info.MessageInfo[0].InterruptObject = Line;
    *Parameters->MessageBased.ConnectionContext.InterruptMessageTable = &Messages.Info;
    Record("messages ");
    return STATUS_SUCCESS;
}

VOID NTAPI IoDisconnectInterruptEx(PIO_DISCONNECT_INTERRUPT_PARAMETERS Parameters)
{
    HOST_CHECK(Parameters->Version == CONNECT_MESSAGE_BASED && Parameters->ConnectionContext.InterruptMessageTable == &Messages.Info);
    Interrupts--;
}

PVOID NTAPI MmGetSystemRoutineAddress(PUNICODE_STRING Name)
{
    return NULL;
}

BOOLEAN NTAPI KeSynchronizeExecution(PKINTERRUPT Interrupt, PKSYNCHRONIZE_ROUTINE Routine, PVOID Context)
{
    HOST_CHECK(Interrupt == Line && Interrupts == 1);
    return Routine(Context);
}

/* The names */
NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT Device, CONST GUID *Class, PUNICODE_STRING Reference, PUNICODE_STRING Name)
{
    static WCHAR Buffer[] = L"\\??\\controller";

    HOST_CHECK(Device == &Lower && !Reference && !memcmp(Class, &GUID_DEVINTERFACE_USB_HOST_CONTROLLER, sizeof(GUID)));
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
    HOST_CHECK(Names == 1 && Name->Length);
    if (!NT_SUCCESS(EnableStatus))
        return EnableStatus;
    EnabledNames += Enable ? 1 : -1;
    return STATUS_SUCCESS;
}

VOID NTAPI RtlFreeUnicodeString(PUNICODE_STRING Name)
{
    HOST_CHECK(Name->Buffer);
    Names--;
    memset(Name, 0, sizeof(*Name));
}

NTSTATUS NTAPI IoCreateSymbolicLink(PUNICODE_STRING Link, PUNICODE_STRING Target)
{
    HOST_CHECK(Link->Length < sizeof(LinkName) && Target->Length < sizeof(LinkTarget));
    if (Fails("the old name"))
        return STATUS_OBJECT_NAME_COLLISION;
    memset(LinkName, 0, sizeof(LinkName));
    memcpy(LinkName, Link->Buffer, Link->Length);
    memset(LinkTarget, 0, sizeof(LinkTarget));
    memcpy(LinkTarget, Target->Buffer, Target->Length);
    Links++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoDeleteSymbolicLink(PUNICODE_STRING Link)
{
    HOST_CHECK(Link->Length && !memcmp(LinkName, Link->Buffer, Link->Length));
    Links--;
    return STATUS_SUCCESS;
}

/* The miniport */
static MPSTATUS NTAPI McStart(PVOID MiniPortExtension, PUSBPORT_RESOURCES Resources)
{
    ULONG i, Used = 0;

    CHECK_EXTENSION();
    CHECK_PASSIVE("StartController");
    for (i = 0; i < 64; i++)
        Used += Controller.Miniport[i] != 0;
    HOST_CHECK_MSG(!Used, "the miniport is started with memory that is not cleared");
    HOST_CHECK(Extension->IsrDpcRundownState == USBPORT_ISR_DPC_RUNDOWN_STOPPING && !(Extension->Flags & USBPORT_FLAG_INTERRUPT_ENABLED));
    HOST_CHECK(!Extension->BusInterface.GetBusData || (Config.Command & PCI_DISABLE_LEVEL_INTERRUPT));
    HOST_CHECK(!Extension->AsyncCallbacks.IsStopped && Interrupts == 1);
    Seen = *Resources;
    Resources->LegacySupport = LegacySupport;
    Record("start ");
    return Fails("the miniport") ? MP_STATUS_HW_ERROR : StartStatus;
}

static VOID NTAPI McStop(PVOID MiniPortExtension, BOOLEAN DisableInterrupts)
{
    CHECK_EXTENSION();
    CHECK_PASSIVE("StopController");
    HOST_CHECK(!DisableInterrupts && Extension->IsrDpcRundownState == USBPORT_ISR_DPC_RUNDOWN_STOPPING && Extension->AsyncCallbacks.IsStopped);
    HOST_CHECK(Interrupts == 1 && !HostTimerSet(&Extension->TimerObject));
    Record("stop ");
}

static VOID NTAPI McEnable(PVOID MiniPortExtension)
{
    HOST_CHECK(Extension->IsrDpcRundownState == 0);
    Record("on ");
}

static VOID NTAPI McDisable(PVOID MiniPortExtension)
{
    Record("off ");
}

static NTSTATUS NTAPI OwnPnp(PDEVICE_OBJECT Device, PIRP Irp)
{
    return USBPORT_FdoPnP(Device, Irp);
}

static PCM_PARTIAL_RESOURCE_DESCRIPTOR AddResource(UCHAR Type, USHORT Flags, ULONGLONG Address, ULONG Length)
{
    PCM_PARTIAL_RESOURCE_LIST List = &Translated.List.List[0].PartialResourceList;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor = &List->PartialDescriptors[List->Count++];

    Translated.List.Count = 1;
    Descriptor->Type = Type;
    Descriptor->Flags = Flags;
    Descriptor->u.Generic.Start.QuadPart = Address;
    Descriptor->u.Generic.Length = Length;
    return Descriptor;
}

static PCM_PARTIAL_RESOURCE_DESCRIPTOR AddInterrupt(USHORT Flags, ULONG Vector)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor = AddResource(CmResourceTypeInterrupt, Flags, 0, 0);

    Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
    if (Flags & CM_RESOURCE_INTERRUPT_MESSAGE)
    {
        Descriptor->u.MessageInterrupt.Translated.Vector = Vector;
        Descriptor->u.MessageInterrupt.Translated.Level = 7;
        Descriptor->u.MessageInterrupt.Translated.Affinity = 5;
    }
    else
    {
        Descriptor->u.Interrupt.Vector = Vector;
        Descriptor->u.Interrupt.Level = 7;
        Descriptor->u.Interrupt.Affinity = 5;
    }
    return Descriptor;
}

/* A controller that has been added, on a PCI bus */
static VOID Reset(ULONG Flags, ULONG Version)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &Interface.Packet;

    BlockCount = 0;
    StartController(Flags, 12000);
    memset(Extension, 0, sizeof(*Extension));
    memset(Controller.Miniport, 0xCC, sizeof(Controller.Miniport));
    Packet->MiniPortVersion = Version;
    Packet->MiniPortExtensionSize = 64;
    Packet->MiniPortResourcesSize = 0x1000;
    Packet->StartController = McStart;
    Packet->StopController = McStop;
    Packet->EnableInterrupts = McEnable;
    Packet->DisableInterrupts = McDisable;
    Extension->Usb2Extension = (PUSB2_HC_EXTENSION)&Controller.Miniport[128];
    Extension->CommonExtension.SelfDevice = &Fdo;
    Extension->CommonExtension.LowerPdoDevice = &Lower;
    Extension->CommonExtension.LowerDevice = &Lower;
    Extension->CommonExtension.DevicePowerState = PowerDeviceD3;
    Extension->BusInterfaceType = PCIBus;
    Extension->MiniPortInterface = &Interface;
    Extension->MiniPortExt = Controller.Miniport;
    USBPORT_InitializeAsyncCallbacks(Extension);
    InitializeListHead(&Extension->EndpointList);
    InitializeListHead(&Extension->DoneTransferList);
    InitializeListHead(&Extension->WorkerList);
    InitializeListHead(&Extension->EpStateChangeList);
    InitializeListHead(&Extension->MapTransferList);
    InitializeListHead(&Extension->DeviceHandleList);
    InitializeListHead(&Extension->IdleIrpList);
    InitializeListHead(&Extension->EndpointClosedList);
    InitializeListHead(&Extension->Aux.TransportRegistrationList);
    InitializeListHead(&Extension->Aux.TimeSyncTrackingList);

    Driver.MajorFunction[IRP_MJ_PNP] = OwnPnp;
    Bus.MajorFunction[IRP_MJ_PNP] = BusPnp;
    Fdo.DriverObject = &Driver;
    Fdo.StackSize = 2;
    Lower.DriverObject = &Bus;
    Lower.StackSize = 1;
    AdapterOperations.Size = sizeof(AdapterOperations);
    AdapterOperations.PutDmaAdapter = PutAdapter;
    AdapterOperations.GetDmaAlignment = GetAlignment;
    AdapterOperations.GetDmaAdapterInfo = GetAdapterInfo;
    Alignment = 1;
    AddressWidth = 0;

    memset(&Config, 0, sizeof(Config));
    Config.VendorID = 0x8086;
    Config.DeviceID = 0x1234;
    Config.RevisionID = 0x56;
    Config.BaseClass = PCI_CLASS_SERIAL_BUS_CTLR;
    Config.SubClass = PCI_SUBCLASS_SB_USB;
    Config.ProgIf = Version == USB_MINIPORT_VERSION_UHCI ? 0 : Version == USB_MINIPORT_VERSION_OHCI ? 0x10 : 0x20;
    HasPci = TRUE;
    HasUsb2 = FALSE;
    PresentSize = sizeof(PCI_DEVICE_PRESENT_INTERFACE);
    PresentQueries = 0;
    HasMessages = IsLine = FALSE;
    memset(&Messages, 0, sizeof(Messages));
    memset(Registers, 0, sizeof(Registers));
    memset(&Translated, 0, sizeof(Translated));
    memset(&Seen, 0, sizeof(Seen));
    memset(SymbolicName, 0, sizeof(SymbolicName));
    memset(LinkName, 0, sizeof(LinkName));
    Translated.List.List[0].InterfaceType = PCIBus;
    AddResource(Flags & USB_MINIPORT_FLAGS_PORT_IO ? CmResourceTypePort : CmResourceTypeMemory,
                Flags & USB_MINIPORT_FLAGS_PORT_IO ? CM_RESOURCE_PORT_IO : 0, 0xE000, sizeof(Registers));
    AddInterrupt(0, 0x31)->ShareDisposition = CmResourceShareShared;
    ValueCount = 0;
    RegisterStatus = EnableStatus = STATUS_SUCCESS;
    StartStatus = MP_STATUS_SUCCESS;
    LegacySupport = 0;
    FailAfter = -1;
    Failed = NULL;
    Mappings = Interrupts = Keys = Threads = Links = EnabledNames = Names = BusReferences = Adapters = AllocatedIrps = 0;
    EventHook = SetEvent;
    HostObjectReferences = 0;
}

static NTSTATUS SendPnp(UCHAR Minor, PCM_RESOURCE_LIST List)
{
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    IoInitializeIrp(&Request.Irp, sizeof(Request), 3);
    Request.Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    IoSetNextIrpStackLocation(&Request.Irp);
    Stack = IoGetCurrentIrpStackLocation(&Request.Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = Minor;
    Stack->DeviceObject = &Fdo;
    Stack->Parameters.StartDevice.AllocatedResources = List;
    Stack->Parameters.StartDevice.AllocatedResourcesTranslated = List;
    Status = USBPORT_FdoPnP(&Fdo, &Request.Irp);
    HOST_CHECK(Request.Irp.Type != IO_TYPE_IRP && Request.Irp.IoStatus.Status == Status);
    return Status;
}

static NTSTATUS Begin(VOID)
{
    return SendPnp(IRP_MN_START_DEVICE, &Translated.List);
}

static VOID CheckReleased(const char *Name)
{
    HOST_CHECK_MSG(!Mappings, "%s: %d mappings are left", Name, (int)Mappings);
    HOST_CHECK_MSG(!Interrupts, "%s: %d interrupts are left", Name, (int)Interrupts);
    HOST_CHECK_MSG(!Keys, "%s: %d keys are left", Name, (int)Keys);
    HOST_CHECK_MSG(!Threads, "%s: %d threads are left", Name, (int)Threads);
    HOST_CHECK_MSG(!Links, "%s: %d links are left", Name, (int)Links);
    HOST_CHECK_MSG(!EnabledNames && !Names, "%s: %d enabled names and %d names are left", Name, (int)EnabledNames, (int)Names);
    HOST_CHECK_MSG(!BusReferences, "%s: %d references of the bus are left", Name, (int)BusReferences);
    HOST_CHECK_MSG(!Adapters && !Buffers, "%s: %d DMA adapters and %u buffers are left", Name, (int)Adapters, (unsigned)Buffers);
    HOST_CHECK_MSG(!AllocatedIrps, "%s: a request is left", Name);
    HOST_CHECK_MSG(!PoolBlocks, "%s: %u blocks of memory are left", Name, (unsigned)PoolBlocks);
    HOST_CHECK_MSG(!HostObjectReferences, "%s: %d references of devices are left", Name, (int)HostObjectReferences);
    HOST_CHECK_MSG(!HostTimerSet(&Extension->TimerObject), "%s: the timer goes on", Name);
    HOST_CHECK_MSG(!(Extension->Flags & (USBPORT_FLAG_HC_STARTED | USBPORT_FLAG_INT_CONNECTED | USBPORT_FLAG_REGISTERED_FDO)), "%s: flags %x are left",
                   Name, (unsigned)Extension->Flags);
    HOST_CHECK(!Extension->DmaAdapter && !Extension->InterruptObject && !Extension->InterruptMessageInfo && !Extension->MessageInterruptsEnabled);
    HOST_CHECK(!Extension->UsbPortResources.ResourceBase && !Extension->BusInterface.GetBusData && !Extension->MiniPortCommonBuffer);
    HOST_CHECK(Extension->CommonExtension.DevicePowerState == PowerDeviceD3);
}

static VOID End(const char *Name)
{
    HOST_CHECK(SendPnp(IRP_MN_STOP_DEVICE, NULL) == STATUS_SUCCESS);
    CheckReleased(Name);
}

/* What a controller has after a start, and in which order it gets it */
static VOID TestStart(VOID)
{
    static const WCHAR Name[] = L"\\??\\controller";
    ULONG Pass;

    Reset(MEMORY_FLAGS | USB_MINIPORT_FLAGS_USB2 | USB_MINIPORT_FLAGS_POLLING | USB_MINIPORT_FLAGS_WAKE_SUPPORT, USB_MINIPORT_VERSION_EHCI);
    Extension->FdoNameNumber = 4;

    /* A stopped controller starts again in the same way */
    for (Pass = 0; Pass < 2; Pass++)
    {
        HOST_CHECK(Begin() == STATUS_SUCCESS);
        CHECK_CALLS("line-off line start on line-on ", "a start");
        HOST_CHECK(Extension->CommonExtension.PnpStateFlags & USBPORT_PNP_STATE_STARTED);
        HOST_CHECK(Extension->CommonExtension.DevicePowerState == PowerDeviceD0);
        HOST_CHECK(Extension->Flags == (USBPORT_FLAG_HC_STARTED | USBPORT_FLAG_INT_CONNECTED | USBPORT_FLAG_INTERRUPT_ENABLED | USBPORT_FLAG_HC_POLLING |
                                        USBPORT_FLAG_HC_WAKE_SUPPORT | USBPORT_FLAG_SELECTIVE_SUSPEND | USBPORT_FLAG_DOS_SYMBOLIC_NAME |
                                        USBPORT_FLAG_REGISTERED_FDO));
        HOST_CHECK(Extension->MiniPortFlags == USBPORT_MPFLAG_INTERRUPTS_ENABLED && HostTimerSet(&Extension->TimerObject) && Extension->TimerValue == 500);
        HOST_CHECK(Extension->VendorID == 0x8086 && Extension->DeviceID == 0x1234 && Extension->RevisionID == 0x56);
        HOST_CHECK(Extension->BaseClass == PCI_CLASS_SERIAL_BUS_CTLR && Extension->SubClass == PCI_SUBCLASS_SB_USB && Extension->ProgIf == 0x20);
        HOST_CHECK(Extension->BusNumber == 3 && Extension->PciDeviceNumber == 0x1D && Extension->PciFunctionNumber == 7);
        HOST_CHECK(Seen.PciBusNumber == 3 && Seen.PciDeviceNumber == 0x1D && Seen.PciFunctionNumber == 7 && !Seen.PciSegment);
        HOST_CHECK(Seen.LowerDeviceObject == &Lower && Seen.StartVA && Seen.StartPA && Seen.ResourceBase == Registers);
        HOST_CHECK(Seen.ResourcesTypes == (USBPORT_RESOURCES_MEMORY | USBPORT_RESOURCES_INTERRUPT) && Seen.IoSpaceLength == sizeof(Registers));
        HOST_CHECK(Extension->UsbAddressBitMap[0] == 1 && Extension->ActiveIrpTable && Extension->PendingIrpTable && !Extension->ActiveIrpTable->irp[0]);
        HOST_CHECK(Mappings == 1 && Interrupts == 1 && !Keys && Threads == 1 && Links == 1 && EnabledNames == 1 && Names == 1 && Adapters == 1);
        HOST_CHECK(IsSame(SymbolicName, Name) && Extension->CommonExtension.IsInterfaceEnabled);
        HOST_CHECK(IsSame(LinkName, L"\\DosDevices\\HCD4") && IsSame(LinkTarget, L"\\Device\\USBFDO-4"));
        HOST_CHECK(FindValue(HardwareKey, L"DetectedLegacyBIOS")->Value == 0);

        HOST_CHECK(SendPnp(IRP_MN_STOP_DEVICE, NULL) == STATUS_SUCCESS);
        CHECK_CALLS("off stop ", "a stop");
        CheckReleased("a stop");
        HOST_CHECK(!(Extension->CommonExtension.PnpStateFlags & USBPORT_PNP_STATE_STARTED) && !Extension->MiniPortFlags && !Extension->TimerFlags);
        memset(Controller.Miniport, 0xCC, 64);
    }

    /* The firmware has worked with the controller */
    LegacySupport = 1;
    HOST_CHECK(Begin() == STATUS_SUCCESS);
    HOST_CHECK((Extension->Flags & USBPORT_FLAG_LEGACY_SUPPORT) && FindValue(HardwareKey, L"DetectedLegacyBIOS")->Value == 1);
    End("legacy support");
    HOST_CHECK(!(Extension->Flags & USBPORT_FLAG_LEGACY_SUPPORT));
}

/* A controller that the firmware describes has no PCI bus above it */
static VOID TestNoPci(VOID)
{
    Reset(MEMORY_FLAGS, USB_MINIPORT_VERSION_OHCI);
    HasPci = FALSE;
    Translated.List.List[0].InterfaceType = ACPIBus;
    HOST_CHECK(Begin() == STATUS_SUCCESS);
    CHECK_CALLS("line start on ", "a controller without a PCI bus");
    HOST_CHECK(!Extension->VendorID && !Extension->DeviceID && !Extension->RevisionID && !Extension->BaseClass && !Extension->ProgIf);
    HOST_CHECK(Description.InterfaceType == ACPIBus && !PresentQueries);
    End("a controller without a PCI bus");
}

static VOID TestFailures(VOID)
{
    static const ULONG Flags[] = { MEMORY_FLAGS | USB_MINIPORT_FLAGS_USB2, MEMORY_FLAGS };
    char Name[96];
    NTSTATUS Status;
    ULONG i, Kind;
    LONG Fail;

    for (i = 0; i < RTL_NUMBER_OF(Flags); i++)
    {
        for (Kind = 0; Kind < 3; Kind++)
        {
            for (Fail = 0; Fail < NO_FAILURE; Fail++)
            {
                Reset(Flags[i], i ? USB_MINIPORT_VERSION_OHCI : USB_MINIPORT_VERSION_EHCI);
                if (Kind == 0)
                    FailAfter = Fail;
                else if (Kind == 1)
                    HostPoolFailAfter = Fail;
                else
                    FailBuffers = Fail;
                Status = Begin();
                if (Kind == 0 ? !Failed : Kind == 1 ? HostPoolFailAfter >= 0 : FailBuffers >= 0)
                    break;
                FailAfter = HostPoolFailAfter = FailBuffers = -1;
                snprintf(Name, sizeof(Name), "controller %u, failure %d of %s", (unsigned)i, (int)Fail,
                         Kind == 0 ? Failed : Kind == 1 ? "the memory" : "the common buffer");
                if (NT_SUCCESS(Status))
                {
                    /* The controller works without this */
                    HOST_CHECK(Extension->Flags & USBPORT_FLAG_HC_STARTED);
                    HOST_CHECK(Kind == 1 || !strcmp(Failed, "a request to the bus") || !strcmp(Failed, "the old name"));
                    End(Name);
                }
                else
                {
                    CheckReleased(Name);
                    HOST_CHECK_MSG(!strstr(Calls, "stop"), "%s: the miniport is stopped without a start", Name);
                }
            }
            FailAfter = HostPoolFailAfter = FailBuffers = -1;
            HOST_CHECK_MSG(Fail > (Kind == 0 ? 9 : Kind == 1 ? 4 : 0) && Fail < NO_FAILURE, "only %d calls can fail", (int)Fail);
            HOST_CHECK(Status == STATUS_SUCCESS);
            End("no failure");
        }
    }
}

static VOID TestStatus(VOID)
{
    static const struct
    {
        MPSTATUS MpStatus;
        NTSTATUS Status;
    } Cases[] =
    {
        { MP_STATUS_FAILURE, STATUS_UNSUCCESSFUL }, { MP_STATUS_NO_RESOURCES, STATUS_INSUFFICIENT_RESOURCES },
        { MP_STATUS_NO_BANDWIDTH, STATUS_INSUFFICIENT_RESOURCES }, { MP_STATUS_ERROR, STATUS_UNSUCCESSFUL },
        { MP_STATUS_NOT_SUPPORTED, STATUS_NOT_SUPPORTED }, { MP_STATUS_HW_ERROR, STATUS_DEVICE_HARDWARE_ERROR },
        { MP_STATUS_UNSUCCESSFUL, STATUS_UNSUCCESSFUL },
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Reset(PORT_FLAGS, USB_MINIPORT_VERSION_UHCI);
        StartStatus = Cases[i].MpStatus;
        HOST_CHECK_MSG(Begin() == Cases[i].Status, "miniport status %u gave %08x", (unsigned)StartStatus, (unsigned)Request.Irp.IoStatus.Status);
        CheckReleased("a miniport that does not start");
        CHECK_CALLS("line-off line start ", "a miniport that does not start");
    }
}

/* A device without its interface works */
static VOID TestNames(VOID)
{
    WCHAR Expected[] = L"\\DosDevices\\HCD?";
    ULONG i;

    Reset(PORT_FLAGS, USB_MINIPORT_VERSION_UHCI);
    RegisterStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    HOST_CHECK_MSG(Begin() == STATUS_SUCCESS, "a controller without an interface does not start");
    HOST_CHECK(!Extension->CommonExtension.IsInterfaceEnabled && !SymbolicName[0]);
    if (Extension->Flags & USBPORT_FLAG_HC_STARTED)
        End("no interface");
    else
        CheckReleased("no interface");

    Reset(PORT_FLAGS, USB_MINIPORT_VERSION_UHCI);
    EnableStatus = STATUS_OBJECT_NAME_EXISTS + 0x80000000;
    HOST_CHECK_MSG(Begin() == STATUS_SUCCESS, "a controller whose interface cannot be enabled does not start");
    HOST_CHECK_MSG(!Names, "the name of an interface that is not enabled is kept");
    if (Extension->Flags & USBPORT_FLAG_HC_STARTED)
        End("interface not enabled");
    else
        CheckReleased("interface not enabled");

    /* An interface that cannot be disabled */
    Reset(PORT_FLAGS, USB_MINIPORT_VERSION_UHCI);
    HOST_CHECK(Begin() == STATUS_SUCCESS);
    EnableStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(SendPnp(IRP_MN_STOP_DEVICE, NULL) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!Names, "the name of an interface that cannot be disabled is kept");

    for (i = 0; i < 36; i++)
    {
        Reset(PORT_FLAGS, USB_MINIPORT_VERSION_UHCI);
        Extension->FdoNameNumber = i;
        HOST_CHECK(Begin() == STATUS_SUCCESS);
        Expected[RTL_NUMBER_OF(Expected) - 2] = L"0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[i];
        HOST_CHECK_MSG(IsSame(LinkName, Expected), "controller %u has another old name", (unsigned)i);
        End("an old name");
    }
}

typedef enum { None, Port, PortInMemory, Memory, LineInterrupt, SharedLine, Latch, Message, MessageOfTwo, Other } KIND;

static VOID TestResources(VOID)
{
    static const struct
    {
        ULONG Flags;
        KIND Kinds[4];
        NTSTATUS Status;
        ULONG Types, Vector, Maps;
        BOOLEAN IsShared, IsLatched, IsSecond;
        ULONG Count;
    } Cases[] =
    {
        { PORT_FLAGS, { Port, LineInterrupt }, STATUS_SUCCESS, 3, 0x31, 0 },
        { PORT_FLAGS, { PortInMemory, SharedLine }, STATUS_SUCCESS, 3, 0x32, 1, TRUE },
        { PORT_FLAGS, { Other, Latch, Memory, Port }, STATUS_SUCCESS, 3, 0x33, 0, FALSE, TRUE },
        { PORT_FLAGS, { Memory, LineInterrupt }, STATUS_INSUFFICIENT_RESOURCES },
        { PORT_FLAGS, { Port }, STATUS_INSUFFICIENT_RESOURCES },
        { PORT_FLAGS, { Port, Memory }, STATUS_INSUFFICIENT_RESOURCES },
        { MEMORY_FLAGS, { Memory, LineInterrupt }, STATUS_SUCCESS, 6, 0x31, 1 },
        { MEMORY_FLAGS, { Port, SharedLine, Memory, LineInterrupt }, STATUS_SUCCESS, 6, 0x32, 1, TRUE },
        { MEMORY_FLAGS, { LineInterrupt, Message, Memory }, STATUS_SUCCESS, 6, 0x41, 1, FALSE, TRUE, FALSE, 1 },
        { MEMORY_FLAGS, { MessageOfTwo, Message, Memory }, STATUS_SUCCESS, 6, 0x42, 1, FALSE, TRUE, FALSE, 2 },
        { MEMORY_FLAGS, { Message, LineInterrupt, Memory, Memory }, STATUS_SUCCESS, 6, 0x41, 1, FALSE, TRUE, FALSE, 1 },
        { MEMORY_FLAGS, { Port, LineInterrupt }, STATUS_INSUFFICIENT_RESOURCES },
        { MEMORY_FLAGS, { Memory }, STATUS_INSUFFICIENT_RESOURCES },
        { MEMORY_FLAGS, { None }, STATUS_INSUFFICIENT_RESOURCES },
        { MEMORY_FLAGS | PORT_FLAGS, { Memory, Port, LineInterrupt }, STATUS_UNSUCCESSFUL },
    };
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Reset(Cases[i].Flags, USB_MINIPORT_VERSION_OHCI);
        memset(&Translated, 0, sizeof(Translated));
        Translated.List.Count = 1;
        Translated.List.List[0].InterfaceType = PCIBus;
        for (j = 0; j < 4; j++)
        {
            switch (Cases[i].Kinds[j])
            {
                case None: break;
                case Port: AddResource(CmResourceTypePort, CM_RESOURCE_PORT_IO, 0xE000, 0x20); break;
                case PortInMemory: AddResource(CmResourceTypePort, 0, 0xE000, 0x20); break;
                case Memory: AddResource(CmResourceTypeMemory, 0, 0xFE000000, 0x80); break;
                case LineInterrupt: AddInterrupt(0, 0x31); break;
                case SharedLine: AddInterrupt(0, 0x32)->ShareDisposition = CmResourceShareShared; break;
                case Latch: AddInterrupt(CM_RESOURCE_INTERRUPT_LATCHED, 0x33); break;
                case Message: AddInterrupt(CM_RESOURCE_INTERRUPT_MESSAGE, 0x41); break;
                case MessageOfTwo: AddInterrupt(CM_RESOURCE_INTERRUPT_MESSAGE, 0x42)->u.MessageInterrupt.Raw.MessageCount = 2; break;
                case Other: AddResource(CmResourceTypeDevicePrivate, 0, 1, 2); break;
            }
        }

        HOST_CHECK_MSG(Begin() == Cases[i].Status, "resources %u: the start gave %08x, not %08x", (unsigned)i, (unsigned)Request.Irp.IoStatus.Status,
                       (unsigned)Cases[i].Status);
        if (!NT_SUCCESS(Cases[i].Status))
        {
            HOST_CHECK_MSG(!strstr(Calls, "start"), "resources %u: the miniport is started without what it needs", (unsigned)i);
            if (Extension->Flags & USBPORT_FLAG_HC_STARTED)
                SendPnp(IRP_MN_STOP_DEVICE, NULL);
            HOST_CHECK_MSG(!Mappings, "resources %u: a mapping is left", (unsigned)i);
            continue;
        }
        HOST_CHECK_MSG(Seen.ResourcesTypes == Cases[i].Types, "resources %u: types %x, not %x", (unsigned)i, (unsigned)Seen.ResourcesTypes,
                       (unsigned)Cases[i].Types);
        HOST_CHECK_MSG(Mappings == (LONG)Cases[i].Maps, "resources %u: %d mappings", (unsigned)i, (int)Mappings);
        HOST_CHECK_MSG(Seen.ResourceBase == (Cases[i].Maps ? (PVOID)Registers : (PVOID)0xE000) && Seen.IoSpaceLength == (Cases[i].Types & 4 ? 0x80 : 0x20),
                       "resources %u: registers %p, length %x", (unsigned)i, Seen.ResourceBase, (unsigned)Seen.IoSpaceLength);
        HOST_CHECK(Seen.InterruptVector == Cases[i].Vector && Seen.InterruptLevel == 7 && Seen.InterruptAffinity == 5);
        HOST_CHECK(Seen.InterruptMessageCount == Cases[i].Count && !Seen.ShareVector == !Cases[i].IsShared);
        HOST_CHECK(Seen.InterruptMode == (Cases[i].IsLatched ? Latched : LevelSensitive));
        HOST_CHECK(LineVector == Cases[i].Vector && LineLevel == 7 && !LineShared == !Cases[i].IsShared && LineMode == Seen.InterruptMode);
        End("a set of resources");
    }

    Reset(MEMORY_FLAGS, USB_MINIPORT_VERSION_OHCI);
    HOST_CHECK(SendPnp(IRP_MN_START_DEVICE, NULL) == STATUS_INSUFFICIENT_RESOURCES);
    CheckReleased("no list of resources");

    Reset(MEMORY_FLAGS, USB_MINIPORT_VERSION_OHCI);
    FailAfter = 0;
    HOST_CHECK(Begin() == STATUS_NONE_MAPPED && !strcmp(Failed, "the registers"));
    CheckReleased("no mapping");
}

static VOID TestInterrupts(VOID)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Interrupt = &Translated.List.List[0].PartialResourceList.PartialDescriptors[1];

    /* Messages. The line stays off */
    Reset(MEMORY_FLAGS | USB_MINIPORT_FLAGS_USB3, USB_MINIPORT_VERSION_XHCI);
    AddInterrupt(CM_RESOURCE_INTERRUPT_MESSAGE, 0x41);
    HasMessages = TRUE;
    HOST_CHECK(Begin() == STATUS_SUCCESS);
    CHECK_CALLS("line-off messages start on ", "messages");
    HOST_CHECK(Extension->MessageInterruptsEnabled && Extension->InterruptMessageInfo == &Messages.Info && Extension->InterruptObject == Line);
    HOST_CHECK((Config.Command & PCI_DISABLE_LEVEL_INTERRUPT) && (Extension->Flags & USBPORT_FLAG_INT_CONNECTED));
    End("messages");

    /* The kernel connects the line in place of the messages */
    Reset(MEMORY_FLAGS | USB_MINIPORT_FLAGS_USB3, USB_MINIPORT_VERSION_XHCI);
    AddInterrupt(CM_RESOURCE_INTERRUPT_MESSAGE, 0x41);
    HasMessages = IsLine = TRUE;
    HOST_CHECK(Begin() == STATUS_SUCCESS);
    CHECK_CALLS("line-off fallback start on line-on ", "a line in place of messages");
    HOST_CHECK(!Extension->MessageInterruptsEnabled && !Extension->InterruptMessageInfo && Extension->InterruptObject == Line);
    End("a line in place of messages");

    /* No messages at all */
    Reset(MEMORY_FLAGS | USB_MINIPORT_FLAGS_USB3, USB_MINIPORT_VERSION_XHCI);
    AddInterrupt(CM_RESOURCE_INTERRUPT_MESSAGE, 0x41);
    HOST_CHECK(Begin() == STATUS_SUCCESS);
    CHECK_CALLS("line-off line start on line-on ", "no messages");
    HOST_CHECK(LineVector == 0x41 && LineMode == Latched && !LineShared);
    End("no messages");

    /* The line of an xHCI controller is shared, whatever the firmware says */
    Reset(MEMORY_FLAGS | USB_MINIPORT_FLAGS_USB3, USB_MINIPORT_VERSION_XHCI);
    Interrupt->ShareDisposition = CmResourceShareDeviceExclusive;
    HOST_CHECK(Begin() == STATUS_SUCCESS && LineShared);
    End("an exclusive line");
    Reset(MEMORY_FLAGS, USB_MINIPORT_VERSION_OHCI);
    Interrupt->ShareDisposition = CmResourceShareDeviceExclusive;
    HOST_CHECK(Begin() == STATUS_SUCCESS && !LineShared);
    End("an exclusive line");
}

static VOID TestDma(VOID)
{
    static const struct
    {
        ULONG Flags, Version, Parameters, Alignment, Width;
        BOOLEAN Is64Bit;
        ULONG Reserved;
    } Cases[] =
    {
        { 0, USB_MINIPORT_VERSION_OHCI, 0, 1, 0, FALSE, 1 },
        { 0, USB_MINIPORT_VERSION_OHCI, 1, 64, 0, FALSE, 1 | 4 },
        { USB_MINIPORT_FLAGS_USB3, USB_MINIPORT_VERSION_XHCI, 0x01000001, 1, 0, TRUE, 2 },
        { USB_MINIPORT_FLAGS_USB3, USB_MINIPORT_VERSION_XHCI, 0x01000000, 1, 0, FALSE, 1 },
        { USB_MINIPORT_FLAGS_USB3, USB_MINIPORT_VERSION_XHCI, 0, 1, 36, TRUE, 2 | 36 << 8 },
        { USB_MINIPORT_FLAGS_USB3, USB_MINIPORT_VERSION_XHCI, MAXULONG, 1, 64, TRUE, 2 },
        { USB_MINIPORT_FLAGS_USB3, 0, 0, 1, 0, TRUE, 2 },
        { 0, USB_MINIPORT_VERSION_XHCI, 3, 128, 40, TRUE, 2 | 4 | 40 << 8 },
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Reset(MEMORY_FLAGS | Cases[i].Flags, Cases[i].Version);
        *(PULONG)&Registers[0x10] = Cases[i].Parameters;
        Alignment = Cases[i].Alignment;
        AddressWidth = Cases[i].Width;
        HOST_CHECK(Begin() == STATUS_SUCCESS);
        HOST_CHECK(Description.Version == DEVICE_DESCRIPTION_VERSION && Description.Master && Description.ScatterGather);
        HOST_CHECK(Description.MaximumLength == MAXULONG);
        HOST_CHECK(Description.InterfaceType == PCIBus && Description.Dma64BitAddresses == Cases[i].Is64Bit &&
                   Description.Dma32BitAddresses == !Cases[i].Is64Bit && Description.DmaWidth == (Cases[i].Is64Bit ? Width64Bits : Width32Bits));
        HOST_CHECK_MSG(Seen.Reserved == Cases[i].Reserved, "case %u: the miniport gets the flags %x", (unsigned)i, (unsigned)Seen.Reserved);
        End("a DMA adapter");
    }

    /* The operations of an older adapter end earlier */
    Reset(MEMORY_FLAGS, USB_MINIPORT_VERSION_OHCI);
    AdapterOperations.Size = FIELD_OFFSET(DMA_OPERATIONS, GetDmaAdapterInfo);
    AddressWidth = 36;
    HOST_CHECK(Begin() == STATUS_SUCCESS && Seen.Reserved == 1);
    End("an older DMA adapter");
}

static VOID TestOptions(VOID)
{
    static const WCHAR Bandwidth[] = L"TotalBusBandwidth", Tt[] = L"IntegratedTT";
    static const struct
    {
        KEY Key;
        const WCHAR *Name;
        ULONG Type, Value;
        BOOLEAN IsSuspended;
    } Suspends[] =
    {
        { ServicesKey, L"DisableSelectiveSuspend", REG_DWORD, 0, TRUE },
        { ServicesKey, L"DisableSelectiveSuspend", REG_DWORD, 1, FALSE },
        { ServicesKey, L"DisableSelectiveSuspend", REG_BINARY, 1, TRUE },
        { SoftwareKey, L"HcDisableAllSelectiveSuspend", REG_DWORD, 0, TRUE },
        { SoftwareKey, L"HcDisableAllSelectiveSuspend", REG_DWORD, 1, FALSE },
        { HardwareKey, L"HcDisableAllSelectiveSuspend", REG_DWORD, 1, TRUE },
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Suspends); i++)
    {
        Reset(PORT_FLAGS, USB_MINIPORT_VERSION_UHCI);
        SetValue(Suspends[i].Key, Suspends[i].Name, Suspends[i].Type, Suspends[i].Value);
        HOST_CHECK(Begin() == STATUS_SUCCESS);
        HOST_CHECK_MSG(((Extension->Flags & USBPORT_FLAG_SELECTIVE_SUSPEND) != 0) == Suspends[i].IsSuspended, "option %u of selective suspend", (unsigned)i);
        End("an option");
    }
    Reset(PORT_FLAGS | USB_MINIPORT_FLAGS_DISABLE_SS, USB_MINIPORT_VERSION_UHCI);
    HOST_CHECK(Begin() == STATUS_SUCCESS && !(Extension->Flags & USBPORT_FLAG_SELECTIVE_SUSPEND));
    End("a miniport without selective suspend");

    /* The option can change until the next start */
    Reset(PORT_FLAGS, USB_MINIPORT_VERSION_UHCI);
    HOST_CHECK(Begin() == STATUS_SUCCESS && (Extension->Flags & USBPORT_FLAG_SELECTIVE_SUSPEND));
    End("a first start");
    SetValue(ServicesKey, L"DisableSelectiveSuspend", REG_DWORD, 1);
    HOST_CHECK(Begin() == STATUS_SUCCESS);
    HOST_CHECK_MSG(!(Extension->Flags & USBPORT_FLAG_SELECTIVE_SUSPEND), "selective suspend stays on when it has been switched off");
    End("a second start");

    for (i = 0; i < 3; i++)
    {
        ULONG Expected = i == 0 ? 12000 : i == 1 ? 448000 : 5000, Frame;

        Reset(MEMORY_FLAGS | (i ? USB_MINIPORT_FLAGS_USB2 : 0), i ? USB_MINIPORT_VERSION_EHCI : USB_MINIPORT_VERSION_OHCI);
        Interface.Packet.MiniPortBusBandwidth = i ? TOTAL_USB20_BUS_BANDWIDTH : TOTAL_USB11_BUS_BANDWIDTH;
        if (i == 2)
            SetValue(SoftwareKey, Bandwidth, REG_DWORD, Expected);
        HOST_CHECK(Begin() == STATUS_SUCCESS);
        HOST_CHECK_MSG(Extension->TotalBusBandwidth == Expected, "case %u: the bandwidth is %u, not %u", (unsigned)i,
                       (unsigned)Extension->TotalBusBandwidth, (unsigned)Expected);
        for (Frame = 0; Frame < RTL_NUMBER_OF(Extension->Bandwidth); Frame++)
            HOST_CHECK(Extension->Bandwidth[Frame] == Extension->TotalBusBandwidth - Extension->TotalBusBandwidth / 10);
        End("the bandwidth");
    }

    for (i = 0; i < 4; i++)
    {
        Reset(MEMORY_FLAGS | USB_MINIPORT_FLAGS_USB2, i == 2 ? 0 : USB_MINIPORT_VERSION_EHCI);
        SetValue(i == 3 ? SoftwareKey : HardwareKey, Tt, REG_DWORD, i != 1);
        HOST_CHECK(Begin() == STATUS_SUCCESS);
        HOST_CHECK_MSG(((Seen.Reserved & USBPORT_RES_INTEGRATED_TT) != 0) == (i == 0), "case %u: the transaction translator of the root hub", (unsigned)i);
        End("a transaction translator");
    }
}

/* A USB 1.1 controller shares its ports with a USB 2.0 controller that is another function of the device */
static VOID TestCompanion(VOID)
{
    static const struct
    {
        ULONG Version;
        BOOLEAN HasUsb2, IsOldBus, IsDisabled, IsCompanion;
        ULONG Queries;
    } Cases[] =
    {
        { USB_MINIPORT_VERSION_UHCI, TRUE, FALSE, FALSE, TRUE, 1 },
        { USB_MINIPORT_VERSION_OHCI, TRUE, FALSE, FALSE, TRUE, 1 },
        { USB_MINIPORT_VERSION_OHCI, FALSE, FALSE, FALSE, FALSE, 1 },
        { USB_MINIPORT_VERSION_OHCI, TRUE, TRUE, FALSE, FALSE, 1 },
        { USB_MINIPORT_VERSION_OHCI, TRUE, FALSE, TRUE, FALSE, 1 },
        { USB_MINIPORT_VERSION_EHCI, TRUE, FALSE, FALSE, FALSE, 0 },
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Reset(MEMORY_FLAGS, Cases[i].Version);
        HasUsb2 = Cases[i].HasUsb2;
        if (Cases[i].IsOldBus)
            PresentSize = FIELD_OFFSET(PCI_DEVICE_PRESENT_INTERFACE, IsDevicePresentEx);
        if (Cases[i].IsDisabled)
            SetValue(ServicesKey, L"DisableCcDetect", REG_DWORD, 1);
        HOST_CHECK(Begin() == STATUS_SUCCESS);
        HOST_CHECK_MSG(((Extension->Flags & USBPORT_FLAG_COMPANION_HC) != 0) == Cases[i].IsCompanion, "case %u: companion", (unsigned)i);
        HOST_CHECK(PresentQueries <= Cases[i].Queries);
        HOST_CHECK_MSG(BusReferences == 1, "case %u: %d references of the bus instead of the one for its configuration space", (unsigned)i,
                       (int)BusReferences);
        BusReferences = 1;
        End("a companion");
    }
}

typedef struct
{
    IO_RESOURCE_REQUIREMENTS_LIST Requirements;
    IO_RESOURCE_DESCRIPTOR Space[16];
} REQUIREMENTS;

static VOID AddRequirement(PIO_RESOURCE_LIST List, UCHAR Type, USHORT Flags, ULONG Minimum, ULONG Maximum)
{
    PIO_RESOURCE_DESCRIPTOR Descriptor = &List->Descriptors[List->Count++];

    memset(Descriptor, 0, sizeof(*Descriptor));
    Descriptor->Type = Type;
    Descriptor->Flags = Flags;
    Descriptor->u.Interrupt.MinimumVector = Minimum;
    Descriptor->u.Interrupt.MaximumVector = Maximum;
}

/* One message for each processor and one more, and a device can only be given a power of two */
static VOID TestMessageLimit(VOID)
{
    static const ULONG Granted[][3] = { /* processors, messages wanted, messages left */
        { 1, 1, 1 }, { 1, 32, 2 }, { 2, 32, 2 }, { 3, 32, 4 }, { 4, 32, 4 }, { 7, 32, 8 }, { 8, 5, 4 }, { 64, 32, 32 } };
    const ULONG Token = CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN;
    static REQUIREMENTS Buffer;
    PIO_RESOURCE_LIST First = Buffer.Requirements.List, Second;
    CCHAR Processors = KeNumberProcessors;
    ULONG i;

    for (i = 0; i < 2 * RTL_NUMBER_OF(Granted); i++)
    {
        const ULONG *Case = Granted[i / 2];
        BOOLEAN IsCount = i & 1; /* some bus drivers write the number of messages */

        Reset(MEMORY_FLAGS, USB_MINIPORT_VERSION_XHCI);
        KeNumberProcessors = (CCHAR)Case[0];
        memset(&Buffer, 0, sizeof(Buffer));
        Buffer.Requirements.AlternativeLists = 2;
        First->Version = First->Revision = 1;
        AddRequirement(First, CmResourceTypeMemory, 0, 11, 12);
        AddRequirement(First, CmResourceTypeInterrupt, CM_RESOURCE_INTERRUPT_MESSAGE, IsCount ? Case[1] : Token - Case[1] + 1, IsCount ? Case[1] : Token);
        AddRequirement(First, CmResourceTypeInterrupt, CM_RESOURCE_INTERRUPT_MESSAGE, IsCount ? 64 : Token - 63, IsCount ? 64 : Token);
        AddRequirement(First, CmResourceTypeInterrupt, 0, 13, 14);
        Second = (PIO_RESOURCE_LIST)&First->Descriptors[First->Count];
        Second->Version = Second->Revision = 2;
        AddRequirement(Second, CmResourceTypeInterrupt, 0, 15, 16);
        Buffer.Requirements.ListSize = (ULONG)((PUCHAR)&Second->Descriptors[1] - (PUCHAR)&Buffer);

        IoInitializeIrp(&Request.Irp, sizeof(Request), 3);
        Request.Irp.IoStatus.Information = (ULONG_PTR)&Buffer;
        IoSetNextIrpStackLocation(&Request.Irp);
        IoGetCurrentIrpStackLocation(&Request.Irp)->MajorFunction = IRP_MJ_PNP;
        IoGetCurrentIrpStackLocation(&Request.Irp)->MinorFunction = IRP_MN_FILTER_RESOURCE_REQUIREMENTS;
        HOST_CHECK(USBPORT_FdoPnP(&Fdo, &Request.Irp) == STATUS_SUCCESS);
        KeNumberProcessors = Processors;

        HOST_CHECK(First->Descriptors[0].u.Interrupt.MinimumVector == 11 && First->Descriptors[0].u.Interrupt.MaximumVector == 12);
        HOST_CHECK_MSG(First->Descriptors[1].u.Interrupt.MinimumVector == (IsCount ? Case[2] : Token - Case[2] + 1) &&
                       First->Descriptors[1].u.Interrupt.MaximumVector == (IsCount ? Case[2] : Token),
                       "%u processors, %u messages: %x to %x", (unsigned)Case[0], (unsigned)Case[1],
                       (unsigned)First->Descriptors[1].u.Interrupt.MinimumVector, (unsigned)First->Descriptors[1].u.Interrupt.MaximumVector);
        HOST_CHECK(First->Version == 1 && First->Descriptors[First->Count - 1].u.Interrupt.MinimumVector == 13);
        HOST_CHECK_MSG(First->Count == (Case[0] + 1 > Case[2] ? 4u : 3u), "%u processors, %u messages: %u descriptors", (unsigned)Case[0],
                       (unsigned)Case[1], (unsigned)First->Count);
        Second = (PIO_RESOURCE_LIST)&First->Descriptors[First->Count];
        HOST_CHECK(Second->Version == 2 && Second->Revision == 2 && Second->Count == 1 && Second->Descriptors[0].u.Interrupt.MinimumVector == 15);
        HOST_CHECK(Buffer.Requirements.ListSize == (ULONG)((PUCHAR)&Second->Descriptors[1] - (PUCHAR)&Buffer));
    }

    Reset(MEMORY_FLAGS, USB_MINIPORT_VERSION_XHCI);
    HOST_CHECK(SendPnp(IRP_MN_FILTER_RESOURCE_REQUIREMENTS, NULL) == STATUS_SUCCESS);
}

int main(int argc, char **argv)
{
    static VOID (*const Tests[])(VOID) = { TestStart, TestNoPci, TestFailures, TestStatus, TestNames, TestResources, TestInterrupts, TestDma, TestOptions,
                                           TestCompanion, TestMessageLimit };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
        if (argc < 2 || (ULONG)atoi(argv[1]) == i)
            Tests[i]();
    return HOST_CHECK_DONE();
}
