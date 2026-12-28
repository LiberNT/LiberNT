/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the driver of a PCI function asks its bus for: the ROM, the root port, a quiet link, a reset, other functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include "port.h"
#include <wdmguid.h>

#define PCI_DECODES             (PCI_ENABLE_IO_SPACE | PCI_ENABLE_MEMORY_SPACE)
#define PCI_RESET_SETTLE_MS     100
#define PCI_PENDING_POLL_MS     10
#define PCI_PENDING_POLLS       10

static const GUID LbpRootPortInterface = {0x83a7734a, 0x84c7, 0x4161, {0x9a, 0x98, 0x60, 0x00, 0xed, 0x0c, 0x4a, 0x33}};
static const GUID LbpQuietLinkInterface = {0x146cd41c, 0xdae3, 0x4437, {0x8a, 0xff, 0x2a, 0xf3, 0xf0, 0x38, 0x09, 0x9b}};

static LIST_ENTRY LbpPciBuses;
static KMUTEX LbpPciBusLock;

#include "linkpower.inl"

VOID
LbpInitializeBusList(VOID)
{
    PAGED_CODE();
    InitializeListHead(&LbpPciBuses);
    KeInitializeMutex(&LbpPciBusLock, 0);
    LbpWatchLinkPower();
}

/* The link of a bus device is free: only the children of a bus are on a list otherwise */
VOID
LbpListBus(PBUS_DEVICE Bus, BOOLEAN Listed)
{
    PAGED_CODE();
    ASSERT(Bus->Fdo && Bus->Pci);
    ASSERT(Bus->Lock.OwnerThread != KeGetCurrentThread());
    ASSERT(IsListEmpty(&Bus->Link) == Listed);
    KeWaitForSingleObject(&LbpPciBusLock, Executive, KernelMode, FALSE, NULL);
    if (Listed)
        InsertTailList(&LbpPciBuses, &Bus->Link);
    else
        RemoveEntryList(&Bus->Link);
    KeReleaseMutex(&LbpPciBusLock, FALSE);
    if (!Listed)
        InitializeListHead(&Bus->Link);
}

PBUS_DEVICE
LbpReferenceErrorBus(PBUS_DEVICE Root, ULONG Number)
{
    PBUS_DEVICE Found = NULL;
    PLIST_ENTRY Link;

    PAGED_CODE();
    ASSERT(Root->NativeAer);
    ASSERT(Root->Wake.ExpressType == PciExpressRootPort);
    KeWaitForSingleObject(&LbpPciBusLock, Executive, KernelMode, FALSE, NULL);
    for (Link = LbpPciBuses.Flink; Link != &LbpPciBuses; Link = Link->Flink)
    {
        PBUS_DEVICE Bus = CONTAINING_RECORD(Link, BUS_DEVICE, Link);
        PBUS_DEVICE Step;

        if (Bus->Segment != Root->Segment || Bus->BusNumber != Number || !Bus->NativeAer)
            continue;
        Step = Bus->Bridge;
        while (Step && Step != Root)
            Step = Step->Bridge;
        if ((Step || Bus == Root->Parent) && NT_SUCCESS(IoAcquireRemoveLock(&Bus->RemoveLock, Root)))
        {
            Found = Bus;
            break;
        }
    }
    KeReleaseMutex(&LbpPciBusLock, FALSE);
    return Found;
}

PBUS_DEVICE
LbpReferenceSlotBus(PBUS_DEVICE Device)
{
    PBUS_DEVICE Found = NULL;
    PLIST_ENTRY Link;

    PAGED_CODE();
    ASSERT(Device->Lock.OwnerThread != KeGetCurrentThread());
    KeWaitForSingleObject(&LbpPciBusLock, Executive, KernelMode, FALSE, NULL);
    for (Link = LbpPciBuses.Flink; Link != &LbpPciBuses; Link = Link->Flink)
    {
        PBUS_DEVICE Bus = CONTAINING_RECORD(Link, BUS_DEVICE, Link);

        if (Bus->Bridge == Device && NT_SUCCESS(IoAcquireRemoveLock(&Bus->RemoveLock, Device)))
        {
            Found = Bus;
            break;
        }
    }
    KeReleaseMutex(&LbpPciBusLock, FALSE);
    return Found;
}

/* A function without a driver that put it to sleep is awake; its lock is held */
BOOLEAN
LbpAwake(PBUS_DEVICE Device)
{
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(!Device->Idle.Slept || Device->Idle.Saved);
    return !Device->PowerLost && (!Device->Idle.Saved || Device->Idle.Slept);
}

/* A memory range of the function below 4 GB that is as large as the ROM */
static BOOLEAN
LbpFindRomWindow(PBUS_DEVICE Device, ULONG Size, PULONG Register, PULONG Value)
{
    ULONG Count = PCI_CONFIGURATION_TYPE(&Device->PciConfig) == PCI_BRIDGE_TYPE ? PCI_TYPE1_ADDRESSES : PCI_TYPE0_ADDRESSES;
    PCM_PARTIAL_RESOURCE_LIST List = &Device->Resources->List->PartialResourceList;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Range;
    ULONG I, Index, High;

    for (I = 0; I < List->Count; ++I)
    {
        Range = &List->PartialDescriptors[I];
        if (Range->Type != CmResourceTypeMemory || LbpIsWindow(Range->Type, Range->Flags) || Range->u.Memory.Length < Size ||
            (ULONGLONG)Range->u.Memory.Start.QuadPart > MAXULONG)
            continue;
        ASSERT(!(Range->u.Memory.Start.LowPart & (Size - 1)));
        for (Index = 0; Index < Count; ++Index)
        {
            *Register = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses) + Index * sizeof(ULONG);
            if (!LbpConfig(Device, *Register, Value, sizeof(*Value), FALSE))
                return FALSE;
            if (*Value & PCI_ADDRESS_IO_SPACE)
                continue;
            High = 0;
            if ((*Value & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT &&
                (++Index == Count || !LbpConfig(Device, *Register + sizeof(ULONG), &High, sizeof(High), FALSE)))
                return FALSE;
            if (!High && (*Value & PCI_ADDRESS_MEMORY_ADDRESS_MASK) == Range->u.Memory.Start.LowPart)
                return TRUE;
        }
    }
    return FALSE;
}

static ULONG
LbpCopyRom(PBUS_DEVICE Device, ULONG Window, PVOID Buffer, ULONG Offset, ULONG Length)
{
    PHYSICAL_ADDRESS Bus, Address;
    ULONG Space = 0;
    PUCHAR Rom;

    Bus.QuadPart = (ULONGLONG)Window + Offset;
    if (!HalTranslateBusAddress(PCIBus, PciHalBusNumber(Device->Segment, Device->BusNumber), Bus, &Space, &Address) || Space)
        return 0;
    Rom = MmMapIoSpace(Address, Length, MmNonCached);
    if (!Rom)
        return 0;
    READ_REGISTER_BUFFER_UCHAR(Rom, Buffer, Length);
    MmUnmapIoSpace(Rom, Length);
    return Length;
}

/*
 * The ROM is assigned no range of its own, so it takes the place of one of the
 * function's for the time of the read. A function may decode its ROM and its
 * other ranges with the same comparator, so nothing else of it is reachable then.
 */
ULONG
LbpReadRom(PBUS_DEVICE Device, PVOID Buffer, ULONG Offset, ULONG Length)
{
    ULONG Rom, Old, Size, Probe = PCI_ADDRESS_ROM_ADDRESS_MASK, Register, Value, Zero = 0, Copied = 0;
    USHORT Command, Quiet, Decode;

    ASSERT(Device->Pci && !Device->Fdo);
    if (PCI_CONFIGURATION_TYPE(&Device->PciConfig) == PCI_DEVICE_TYPE)
        Rom = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.ROMBaseAddress);
    else if (PCI_CONFIGURATION_TYPE(&Device->PciConfig) == PCI_BRIDGE_TYPE)
        Rom = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.ROMBaseAddress);
    else
        return 0;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL || !Length || !Device->Resources || LbpDebuggerPath(Device))
        return 0;
    KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
    if (LbpAwake(Device) && LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Command, sizeof(Command), FALSE) &&
        Command != MAXUSHORT && LbpConfig(Device, Rom, &Old, sizeof(Old), FALSE))
    {
        Quiet = Command & ~PCI_DECODES;
        Decode = Quiet | PCI_ENABLE_MEMORY_SPACE;
        LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Quiet, sizeof(Quiet), TRUE);
        LbpConfig(Device, Rom, &Probe, sizeof(Probe), TRUE);
        if (!LbpConfig(Device, Rom, &Probe, sizeof(Probe), FALSE))
            Probe = 0;
        Probe &= PCI_ADDRESS_ROM_ADDRESS_MASK;
        Size = Probe & (0UL - Probe);
        /* TODO: a ROM larger than every range the function has below 4 GB is not read */
        if (Offset < Size && LbpFindRomWindow(Device, Size, &Register, &Value))
        {
            Probe = (Value & PCI_ADDRESS_MEMORY_ADDRESS_MASK) | PCI_ROMADDRESS_ENABLED;
            if (LbpConfig(Device, Register, &Zero, sizeof(Zero), TRUE) && LbpConfig(Device, Rom, &Probe, sizeof(Probe), TRUE) &&
                LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Decode, sizeof(Decode), TRUE))
                Copied = LbpCopyRom(Device, Probe & PCI_ADDRESS_ROM_ADDRESS_MASK, Buffer, Offset, min(Length, Size - Offset));
            LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Quiet, sizeof(Quiet), TRUE);
            LbpConfig(Device, Register, &Value, sizeof(Value), TRUE);
        }
        LbpConfig(Device, Rom, &Old, sizeof(Old), TRUE);
        LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Command, sizeof(Command), TRUE);
    }
    KeReleaseMutex(&Device->Lock, FALSE);
    return Copied;
}

static UCHAR
LbpExpressType(PBUS_DEVICE Device, PUSHORT Offset)
{
    PCI_EXPRESS_CAPABILITIES_REGISTER Kind;

    if (!LbpFindCapability(Device, PCI_CAPABILITY_ID_PCI_EXPRESS, Offset) ||
        !LbpConfig(Device, *Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, ExpressCapabilities), &Kind, sizeof(Kind), FALSE))
        return MAXUCHAR;
    return Kind.DeviceType;
}

VOID
LbpPublishExpressType(PBUS_DEVICE Device)
{
    /* pciprop.h assigns different numbers to PCIe functions operating as PCI. */
    static const DEVPROPKEY DEVPKEY_PciDevice_DeviceType = {{0x3ab22e31, 0x8264, 0x4b4e, {0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62}}, 1};
    static const UCHAR Types[] =
    {
        [PciExpressEndpoint] = 2,
        [PciExpressLegacyEndpoint] = 3,
        [PciExpressRootPort] = 8,
        [PciExpressUpstreamSwitchPort] = 9,
        [PciExpressDownstreamSwitchPort] = 10,
        [PciExpressToPciXBridge] = 11,
        [PciXToExpressBridge] = 12,
        [PciExpressRootComplexIntegratedEndpoint] = 4,
        [PciExpressRootComplexEventCollector] = 14
    };
    UCHAR Kind = Device->Wake.ExpressType;
    ULONG Type;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Device->Pci && !Device->Fdo);
    if (Kind >= RTL_NUMBER_OF(Types) || !Types[Kind] || !PsIsSystemThread(PsGetCurrentThread()))
        return;
    Type = Device->NativeExpress ? Types[Kind] : PCI_CONFIGURATION_TYPE(&Device->PciConfig) == PCI_BRIDGE_TYPE ? 13 : 5;
    Status = IoSetDevicePropertyData(Device->Self, &DEVPKEY_PciDevice_DeviceType, LOCALE_NEUTRAL, 0, DEVPROP_TYPE_UINT32, sizeof(Type), &Type);
    if (!NT_SUCCESS(Status))
        DPRINT1("PCI: cannot publish device type for %02lx:%lx, 0x%08lx\n", Device->BusNumber, Device->Address, Status);
}

static BOOLEAN
LbpBelowRootPort(PBUS_DEVICE Device)
{
    USHORT Offset;
    UCHAR Type = LbpExpressType(Device, &Offset);

    return (Type == PciExpressEndpoint || Type == PciExpressLegacyEndpoint) && Device->Bridge &&
           LbpExpressType(Device->Bridge, &Offset) == PciExpressRootPort;
}

static ULONG NTAPI
LbpReadRootPort(PVOID Context, PVOID Buffer, ULONG Offset, ULONG Length)
{
    PBUS_DEVICE Port = ((PBUS_DEVICE)Context)->Bridge;

    ASSERT(Port != NULL);
    if (Length <= PCI_EXTENDED_CONFIG_LENGTH && Offset <= PCI_EXTENDED_CONFIG_LENGTH - Length)
        return PciHalReadConfig(Port->Segment, Port->BusNumber, Port->SlotNumber.u.AsULONG, Buffer, Offset, Length);
    RtlFillMemory(Buffer, Length, 0xFF);
    return 0;
}

static ULONG NTAPI
LbpWriteRootPort(PVOID Context, PVOID Buffer, ULONG Offset, ULONG Length)
{
    PBUS_DEVICE Port = ((PBUS_DEVICE)Context)->Bridge;

    ASSERT(Port != NULL);
    if (Length > PCI_EXTENDED_CONFIG_LENGTH || Offset > PCI_EXTENDED_CONFIG_LENGTH - Length)
        return 0;
    return PciHalWriteConfig(Port->Segment, Port->BusNumber, Port->SlotNumber.u.AsULONG, Buffer, Offset, Length);
}

/* The functions the caller gets ready to lose stay where they are until it gives the link back; the lock of the bus is held */
static NTSTATUS
LbpFreeLink(PBUS_DEVICE Bus)
{
    NTSTATUS Status = STATUS_SUCCESS, Returned;
    PBUS_DEVICE Child;
    PLIST_ENTRY Link;

    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    for (Link = Bus->Children.Flink; Link != &Bus->Children; Link = Link->Flink)
    {
        Child = CONTAINING_RECORD(Link, BUS_DEVICE, Link);
        if (!Child->Quiet)
            continue;
        KeWaitForSingleObject(&Child->Lock, Executive, KernelMode, FALSE, NULL);
        Child->Quiet = FALSE;
        Returned = LbpReturnFunction(Child);
        KeReleaseMutex(&Child->Lock, FALSE);
        IoReleaseRemoveLock(&Child->RemoveLock, Bus);
        if (!NT_SUCCESS(Returned))
            Status = Returned;
    }
    Bus->QuietOwner = NULL;
    return Status;
}

static NTSTATUS NTAPI
LbpEnterQuietLink(PVOID Context)
{
    PBUS_DEVICE Device = Context, Bus = Device->Parent, Child;
    NTSTATUS Status = STATUS_SUCCESS;
    PLIST_ENTRY Link;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_UNSUCCESSFUL;
    ASSERT(Device->Pci && !Device->Fdo);
    KeWaitForSingleObject(&Bus->Lock, Executive, KernelMode, FALSE, NULL);
    if (Bus->QuietOwner)
        Status = STATUS_UNSUCCESSFUL;
    else if (!Device->Started)
        Status = STATUS_INVALID_DEVICE_STATE;
    else
    {
        Bus->QuietOwner = Device;
        for (Link = Bus->Children.Flink; Link != &Bus->Children && NT_SUCCESS(Status); Link = Link->Flink)
        {
            Child = CONTAINING_RECORD(Link, BUS_DEVICE, Link);
            if (Child->Missing)
                continue;
            Status = IoAcquireRemoveLock(&Child->RemoveLock, Bus);
            if (!NT_SUCCESS(Status))
                break;
            KeWaitForSingleObject(&Child->Lock, Executive, KernelMode, FALSE, NULL);
            ASSERT(!Child->Quiet);
            if (Child == Device && !LbpAwake(Child))
                Status = STATUS_INVALID_DEVICE_STATE;
            else
                LbpHoldFunction(Child);
            Child->Quiet = TRUE;
            KeReleaseMutex(&Child->Lock, FALSE);
        }
        if (!NT_SUCCESS(Status))
            LbpFreeLink(Bus);
    }
    KeReleaseMutex(&Bus->Lock, FALSE);
    return Status;
}

static NTSTATUS NTAPI
LbpExitQuietLink(PVOID Context)
{
    PBUS_DEVICE Device = Context, Bus = Device->Parent;
    NTSTATUS Status = STATUS_INVALID_DEVICE_STATE;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_UNSUCCESSFUL;
    KeWaitForSingleObject(&Bus->Lock, Executive, KernelMode, FALSE, NULL);
    if (Bus->QuietOwner == Device)
        Status = LbpFreeLink(Bus);
    KeReleaseMutex(&Bus->Lock, FALSE);
    if (NT_SUCCESS(Status) && Device->NativeExpress)
        LbpUpdateLinkPower(Device);
    return Status;
}

static NTSTATUS
LbpResetCapability(PBUS_DEVICE Device, PUSHORT Offset)
{
    PCI_EXPRESS_DEVICE_CAPABILITIES_REGISTER Limits;

    if (!Device->NativeExpress || !LbpFindCapability(Device, PCI_CAPABILITY_ID_PCI_EXPRESS, Offset))
        return STATUS_NOT_SUPPORTED;
    if (!LbpConfig(Device, *Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceCapabilities), &Limits, sizeof(Limits), FALSE))
        return STATUS_DEVICE_NOT_CONNECTED;
    return Limits.FunctionLevelResetCapability ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;
}

/* The function stops sending first, and nobody talks to it for 100 ms after the reset */
static BOOLEAN
LbpIssueFlr(PBUS_DEVICE Device, USHORT Offset)
{
    PCI_EXPRESS_DEVICE_CONTROL_REGISTER Control;
    PCI_EXPRESS_DEVICE_STATUS_REGISTER State;
    ULONG I;

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Device->NativeExpress);
    ASSERT(Device->Idle.Slept);
    if (!LbpConfig(Device, Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl), &Control, sizeof(Control), FALSE))
        return FALSE;
    for (I = 0; I < PCI_PENDING_POLLS; ++I)
    {
        if (!LbpConfig(Device, Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceStatus), &State, sizeof(State), FALSE))
            return FALSE;
        if (!State.TransactionsPending)
            break;
        LbpWaitForFunction(PCI_PENDING_POLL_MS);
    }
    Control.InitiateFunctionLevelReset = 1;
    if (!LbpConfig(Device, Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl), &Control, sizeof(Control), TRUE))
        return FALSE;
    LbpWaitForFunction(PCI_RESET_SETTLE_MS);
    return TRUE;
}

static NTSTATUS
LbpResetFunction(PBUS_DEVICE Device)
{
    USHORT Offset, Command = PCI_DISABLE_LEVEL_INTERRUPT;
    BOOLEAN Flr, Power = FALSE, Changed, Success;
    NTSTATUS Status;

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    if (!LbpAwake(Device) || Device->Idle.Slept || Device->Quiet)
        return STATUS_INVALID_DEVICE_STATE;
    Status = LbpResetCapability(Device, &Offset);
    Flr = NT_SUCCESS(Status);
    if (!Flr)
    {
        if (Status != STATUS_NOT_SUPPORTED || PCI_CONFIGURATION_TYPE(&Device->PciConfig) != PCI_DEVICE_TYPE || LbpDebuggerPath(Device))
            return Status;
        Power = LbpFindCapability(Device, PCI_CAPABILITY_ID_POWER_MANAGEMENT, &Offset);
        if (!Power && Device->Started)
            return STATUS_NOT_SUPPORTED;
    }
    LbpHoldFunction(Device);
    if (!Device->Idle.Slept)
        return STATUS_DEVICE_NOT_CONNECTED;
    ASSERT(Device->Idle.Saved);
    Success = LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Command, sizeof(Command), TRUE);
    if (Success && Flr)
        Success = LbpIssueFlr(Device, Offset);
    else if (Success && Power)
        Success = LbpWriteState(Device, PowerDeviceD3, &Changed) && Changed;
    /* An unstarted function without either capability still gets its configuration back. */
    Status = LbpReturnFunction(Device);
    return !NT_SUCCESS(Status) || Success ? Status : STATUS_DEVICE_NOT_CONNECTED;
}

static NTSTATUS
LbpReset(PVOID Context, DEVICE_RESET_TYPE Type, ULONG Flags, PVOID Options)
{
    PFUNCTION_LEVEL_DEVICE_RESET_PARAMETERS Parameters = Options;
    PBUS_DEVICE Device = Context;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Flags);
    ASSERT(Device->Pci && !Device->Fdo);
    if (Type != FunctionLevelDeviceReset)
        return STATUS_NOT_SUPPORTED;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;
    KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
    Status = LbpResetFunction(Device);
    KeReleaseMutex(&Device->Lock, FALSE);
    if (NT_SUCCESS(Status) && Device->NativeExpress)
        LbpUpdateLinkPower(Device);
    if (Parameters && Parameters->Size >= sizeof(*Parameters) && Parameters->DeviceResetCompletion)
        Parameters->DeviceResetCompletion(Status, Parameters->CompletionContext);
    return Status;
}

static BOOLEAN
LbpMatches(PBUS_DEVICE Device, PPCI_DEVICE_PRESENCE_PARAMETERS Wanted)
{
    PPCI_COMMON_CONFIG Config = &Device->PciConfig;

    if ((Wanted->Flags & PCI_USE_VENDEV_IDS) && (Config->VendorID != Wanted->VendorID || Config->DeviceID != Wanted->DeviceID))
        return FALSE;
    if ((Wanted->Flags & PCI_USE_REVISION) && Config->RevisionID != Wanted->RevisionID)
        return FALSE;
    if ((Wanted->Flags & PCI_USE_CLASS_SUBCLASS) && (Config->BaseClass != Wanted->BaseClass || Config->SubClass != Wanted->SubClass))
        return FALSE;
    if ((Wanted->Flags & PCI_USE_PROGIF) && Config->ProgIf != Wanted->ProgIf)
        return FALSE;
    return !(Wanted->Flags & PCI_USE_SUBSYSTEM_IDS) ||
           PciIdsSubsystem(Device) == (((ULONG)Wanted->SubSystemID << 16) | Wanted->SubVendorID);
}

/* Local is the function that asks when only its own bus or device counts */
static BOOLEAN
LbpFindPresent(PBUS_DEVICE Local, PPCI_DEVICE_PRESENCE_PARAMETERS Wanted)
{
    PLIST_ENTRY Bus, Link;
    PBUS_DEVICE Parent, Child;
    BOOLEAN Found = FALSE;

    PAGED_CODE();
    KeWaitForSingleObject(&LbpPciBusLock, Executive, KernelMode, FALSE, NULL);
    for (Bus = LbpPciBuses.Flink; Bus != &LbpPciBuses && !Found; Bus = Bus->Flink)
    {
        Parent = CONTAINING_RECORD(Bus, BUS_DEVICE, Link);
        if (Local && Parent != Local->Parent)
            continue;
        KeWaitForSingleObject(&Parent->Lock, Executive, KernelMode, FALSE, NULL);
        for (Link = Parent->Children.Flink; Link != &Parent->Children && !Found; Link = Link->Flink)
        {
            Child = CONTAINING_RECORD(Link, BUS_DEVICE, Link);
            if (Child->Missing || (Local && (Wanted->Flags & PCI_USE_LOCAL_DEVICE) &&
                                   Child->SlotNumber.u.bits.DeviceNumber != Local->SlotNumber.u.bits.DeviceNumber))
                continue;
            Found = LbpMatches(Child, Wanted);
        }
        KeReleaseMutex(&Parent->Lock, FALSE);
    }
    KeReleaseMutex(&LbpPciBusLock, FALSE);
    return Found;
}

static BOOLEAN NTAPI
LbpPresentEx(PVOID Context, PPCI_DEVICE_PRESENCE_PARAMETERS Wanted)
{
    if (!Wanted || Wanted->Size < sizeof(*Wanted) || !(Wanted->Flags & (PCI_USE_VENDEV_IDS | PCI_USE_CLASS_SUBCLASS)) ||
        (!(Wanted->Flags & PCI_USE_VENDEV_IDS) && (Wanted->Flags & (PCI_USE_REVISION | PCI_USE_SUBSYSTEM_IDS))) ||
        (!(Wanted->Flags & PCI_USE_CLASS_SUBCLASS) && (Wanted->Flags & PCI_USE_PROGIF)))
        return FALSE;
    return LbpFindPresent((Wanted->Flags & (PCI_USE_LOCAL_BUS | PCI_USE_LOCAL_DEVICE)) ? Context : NULL, Wanted);
}

static BOOLEAN NTAPI
LbpIsPresent(USHORT VendorID, USHORT DeviceID, UCHAR RevisionID, USHORT SubVendorID, USHORT SubSystemID, ULONG Flags)
{
    PCI_DEVICE_PRESENCE_PARAMETERS Wanted = {0};

    Wanted.Size = sizeof(Wanted);
    Wanted.Flags = (Flags & (PCI_USE_REVISION | PCI_USE_SUBSYSTEM_IDS)) | PCI_USE_VENDEV_IDS;
    Wanted.VendorID = VendorID;
    Wanted.DeviceID = DeviceID;
    Wanted.RevisionID = RevisionID;
    Wanted.SubVendorID = SubVendorID;
    Wanted.SubSystemID = SubSystemID;
    return LbpFindPresent(NULL, &Wanted);
}

/* STATUS_NOT_FOUND for an interface that is not one of these */
NTSTATUS
LbpQueryFunction(PBUS_DEVICE Device, PIO_STACK_LOCATION Stack, PINTERFACE_REFERENCE Reference, PINTERFACE_DEREFERENCE Dereference)
{
    const GUID *Type = Stack->Parameters.QueryInterface.InterfaceType;
    PINTERFACE Interface = Stack->Parameters.QueryInterface.Interface;
    PDEVICE_RESET_INTERFACE_STANDARD Reset = (PVOID)Interface;
    PPCI_DEVICE_PRESENT_INTERFACE Present = (PVOID)Interface;
    PPCI_EXPRESS_ROOT_PORT_INTERFACE Port = (PVOID)Interface;
    PPCI_EXPRESS_LINK_QUIESCENT_INTERFACE Quiet = (PVOID)Interface;
    USHORT Version = Stack->Parameters.QueryInterface.Version, Size, Offset;
    BOOLEAN Vga;

    PAGED_CODE();
    ASSERT(Device->Pci && !Device->Fdo);
    if (IsEqualGUID(Type, &GUID_PCI_DEVICE_PRESENT_INTERFACE))
        Size = sizeof(*Present);
    else if (IsEqualGUID(Type, &GUID_DEVICE_RESET_INTERFACE_STANDARD))
        Size = RTL_SIZEOF_THROUGH_FIELD(DEVICE_RESET_INTERFACE_STANDARD, Reserved);
    else if (IsEqualGUID(Type, &LbpRootPortInterface))
    {
        Size = sizeof(*Port);
        if (Version > PCI_EXPRESS_ROOT_PORT_INTERFACE_VERSION || !LbpBelowRootPort(Device))
            return STATUS_NOT_SUPPORTED;
    }
    else if (IsEqualGUID(Type, &LbpQuietLinkInterface))
    {
        Size = sizeof(*Quiet);
        Vga = (Device->PciConfig.BaseClass == PCI_CLASS_DISPLAY_CTLR && Device->PciConfig.SubClass == PCI_SUBCLASS_VID_VGA_CTLR) ||
              (Device->PciConfig.BaseClass == PCI_CLASS_PRE_20 && Device->PciConfig.SubClass == PCI_SUBCLASS_PRE_20_VGA);
        if (Version > PCI_EXPRESS_LINK_QUIESCENT_INTERFACE_VERSION || !Vga || !LbpBelowRootPort(Device))
            return STATUS_NOT_SUPPORTED;
    }
    else
        return STATUS_NOT_FOUND;
    if (!Version || !Interface)
        return STATUS_NOT_SUPPORTED;
    if (Stack->Parameters.QueryInterface.Size < Size)
        return STATUS_BUFFER_TOO_SMALL;

    Interface->Size = Size;
    Interface->Version = 1;
    Interface->Context = Device;
    Interface->InterfaceReference = Reference;
    Interface->InterfaceDereference = Dereference;
    if (IsEqualGUID(Type, &GUID_PCI_DEVICE_PRESENT_INTERFACE))
    {
        Present->IsDevicePresent = LbpIsPresent;
        Present->IsDevicePresentEx = LbpPresentEx;
    }
    else if (IsEqualGUID(Type, &GUID_DEVICE_RESET_INTERFACE_STANDARD))
    {
        RtlZeroMemory((PUCHAR)Reset + sizeof(*Interface), Size - sizeof(*Interface));
        Reset->DeviceReset = LbpReset;
        Reset->SupportedResetTypes = NT_SUCCESS(LbpResetCapability(Device, &Offset)) ? 1UL << FunctionLevelDeviceReset : 0;
    }
    else if (IsEqualGUID(Type, &LbpRootPortInterface))
    {
        Port->ReadConfigSpace = LbpReadRootPort;
        Port->WriteConfigSpace = LbpWriteRootPort;
    }
    else
    {
        Quiet->PciExpressEnterLinkQuiescentMode = LbpEnterQuietLink;
        Quiet->PciExpressExitLinkQuiescentMode = LbpExitQuietLink;
    }
    Reference(Device);
    return STATUS_SUCCESS;
}
