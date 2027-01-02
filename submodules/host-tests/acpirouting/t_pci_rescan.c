/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI functions that come and go while their bus runs, and where their ranges are put
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/pci.c"
#include "ntos/bus/pciwindow.c"
#include "ntos/bus/pcirange.c"
#include <hostrt.h>
#include "memio.h"
#include "rescan_bus.h"
#include "empty_slot.h"
#include "pci_payload.h"

#define BUS 3
#define DECODES (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_IO_SPACE)
#define WIDE (PCI_TYPE_64BIT | PCI_ADDRESS_MEMORY_PREFETCHABLE)
#define ID(Device) (0x1B360000 | (Device))

typedef struct
{
    BOOLEAN Present, Stuck, Mute, LoseBusRead, LoseRestore;
    ULONG Refuse, BusWrites, WindowWrites;
    PCI_COMMON_HEADER Fixed;
    PCI_COMMON_CONFIG Config;
    ULONG Masks[PCI_TYPE0_ADDRESSES];
} FUNCTION;

static FUNCTION Functions[PCI_MAX_DEVICES][PCI_MAX_FUNCTION], *Returning, *Behind, *Deeper;
static BUS_DEVICE Bus, Bridge;
static DEVICE_OBJECT BusObject;
static ULONG Writes, Deleted, Asked, References;
static BOOLEAN Awake;
static ULONG Retries, Delays;
static ULONG PortWrites, Invalidations, FailProbeWrite;
static FUNCTION ParentPort;
static BOOLEAN RefusePayload;

VOID
LbpWaitForFunction(ULONG Milliseconds)
{
    HOST_CHECK(Milliseconds == 10 && KeGetCurrentIrql() == PASSIVE_LEVEL);
    ++Delays;
}

static BOOLEAN Restarting;

static FUNCTION *
Find(ULONG Slot)
{
    PCI_SLOT_NUMBER Number = {.u.AsULONG = Slot};
    return &Functions[Number.u.bits.DeviceNumber][Number.u.bits.FunctionNumber];
}

ULONG NTAPI
HalGetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Number, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    FUNCTION *Function = Find(Slot);

    if (Number == Bridge.BusNumber && Slot == Bridge.SlotNumber.u.AsULONG)
    {
        HOST_CHECK(Offset + Length <= sizeof(Bridge.PciConfig));
        memcpy(Buffer, (PUCHAR)(ParentPort.Present ? &ParentPort.Config : &Bridge.PciConfig) + Offset, Length);
        return Length;
    }
    if (Number > BUS)
    {
        HOST_CHECK(Number <= Bus.LastBus);
        Function = Slot ? NULL : Number == BUS + 1 ? Behind : Deeper;
    }
    HOST_CHECK(Offset + Length <= sizeof(PCI_COMMON_CONFIG));
    if (Function && Function->LoseBusRead && Offset == FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.PrimaryBus))
    {
        Function->LoseBusRead = FALSE;
        return 0;
    }
    if (Number == BUS && !Slot && !Offset && Length == sizeof(ULONG) && Retries)
    {
        --Retries;
        *(PULONG)Buffer = 0xffff0001;
        return Length;
    }
    if (Function && Function->Present)
        memcpy(Buffer, (PUCHAR)&Function->Config + Offset, Length);
    else
        memset(Buffer, 0xFF, Length);
    return Length;
}

ULONG NTAPI
HalSetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Number, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    const ULONG First = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses);
    FUNCTION *Function = Find(Slot);
    ULONG Index = (Offset - First) / sizeof(ULONG);
    PULONG Range;

    if (Offset == PCI_COMMON_HDR_LENGTH + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl))
    {
        HOST_CHECK(Length == sizeof(USHORT));
        if (Number == Bridge.BusNumber)
        {
            HOST_CHECK(!Slot && Bus.Lock.OwnerThread && Bridge.Lock.OwnerThread);
            HOST_CHECK(Bridge.NativeExpress && Bridge.Started);
            ++PortWrites;
            if (!RefusePayload)
                memcpy((PUCHAR)&Bridge.PciConfig + Offset, Buffer, Length);
        }
        else
        {
            HOST_CHECK(Number == BUS && Function->Present);
            memcpy((PUCHAR)&Function->Config + Offset, Buffer, Length);
        }
        return Length;
    }
    if (Number == Bridge.BusNumber && ParentPort.Present)
    {
        HOST_CHECK(!Bridge.Started || Restarting);
        Function = &ParentPort;
    }
    else if (Number > BUS)
        Function = Number == BUS + 1 ? Behind : Deeper;
    HOST_CHECK(Function && Function->Present && Offset + Length <= sizeof(Function->Config));
    if (!Function)
        return 0;
    if (Function->Mute)
        return 0;
    ++Writes;
    if (Function->Refuse && Offset == Function->Refuse)
        return Length;
    if (PCI_CONFIGURATION_TYPE(&Function->Config) == PCI_BRIDGE_TYPE && Offset >= FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.PrimaryBus))
    {
        HOST_CHECK(!(Function->Config.Command & DECODES));
        HOST_CHECK(Offset != FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.IOBase) || Length == sizeof(USHORT));
        if (Offset == FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.PrimaryBus))
            ++Function->BusWrites;
        else
        {
            ++Function->WindowWrites;
            if (Function == &ParentPort && Function->WindowWrites == FailProbeWrite)
                return 0;
        }
    }
    if (Offset < First || Index >= (PCI_CONFIGURATION_TYPE(&Function->Config) == PCI_BRIDGE_TYPE ? PCI_TYPE1_ADDRESSES : PCI_TYPE0_ADDRESSES))
    {
        PUCHAR Bytes = (PUCHAR)&Function->Config + Offset;

        HOST_CHECK(Offset + Length <= sizeof(Function->Fixed));
        for (ULONG I = 0; I < Length; ++I)
        {
            UCHAR Fixed = ((PUCHAR)&Function->Fixed)[Offset + I];

            Bytes[I] = (Bytes[I] & Fixed) | (((PUCHAR)Buffer)[I] & ~Fixed);
        }
        return Length;
    }
    /* A range that moves while it is decoded may answer for another device */
    HOST_CHECK(Length == sizeof(ULONG));
    HOST_CHECK(!(Function->Config.Command & DECODES & ~Function->Fixed.Command) || Function->Refuse == FIELD_OFFSET(PCI_COMMON_CONFIG, Command));
    Range = &Function->Config.u.type0.BaseAddresses[Index];
    if (Function->LoseRestore && *(PULONG)Buffer != MAXULONG)
    {
        Function->LoseRestore = FALSE;
        return Length;
    }
    if (!Function->Stuck || *(PULONG)Buffer == MAXULONG || !Function->Masks[Index])
        *Range = (*(PULONG)Buffer & Function->Masks[Index]) | (*Range & ~Function->Masks[Index]);
    return Length;
}

ULONG_PTR NTAPI KeIpiGenericCall(PKIPI_BROADCAST_WORKER Function, ULONG_PTR Argument) { return Function(Argument); }
ULONG NTAPI KeQueryActiveProcessorCountEx(USHORT Group) { return 1; }
PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag) { return calloc(1, Size); }
VOID NTAPI ExFreePoolWithTag(PVOID Block, ULONG Tag) { free(Block); }
VOID NTAPI ExFreePool(PVOID Block) { free(Block); }
LONG_PTR FASTCALL ObfReferenceObject(PVOID Object) { return ++References; }

NTSTATUS NTAPI
RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE Table, PVOID Context, PVOID Environment)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

/* A function in a reset answers again once the lock of its device is free */
NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PKMUTEX Mutex = Object;

    HOST_CHECK(!Mutex->OwnerThread && !Timeout);
    HOST_CHECK(Mutex == &Bus.Lock || Bus.Lock.OwnerThread);
    if (Mutex != &Bus.Lock && Mutex != &Bridge.Lock && Returning)
        Returning->Present = TRUE;
    Mutex->OwnerThread = KeGetCurrentThread();
    return STATUS_SUCCESS;
}

LONG NTAPI
KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex->OwnerThread == KeGetCurrentThread());
    Mutex->OwnerThread = NULL;
    return 0;
}

VOID NTAPI
IoInvalidateDeviceState(PDEVICE_OBJECT Object)
{
    HOST_CHECK(Object == &BusObject && Bridge.Started);
    ++Invalidations;
}

VOID NTAPI
IoInvalidateDeviceRelations(PDEVICE_OBJECT Object, DEVICE_RELATION_TYPE Type)
{
    HOST_CHECK(Object == &BusObject && Type == BusRelations);
    ++Asked;
}

NTSTATUS
LbpCreateChild(PBUS_DEVICE Parent, PBUS_DEVICE *Child)
{
    PDEVICE_OBJECT Object = calloc(1, sizeof(*Object));

    HOST_CHECK(Parent == &Bus && Bus.Lock.OwnerThread);
    *Child = calloc(1, sizeof(**Child));
    Object->Flags = DO_DEVICE_INITIALIZING;
    Object->DeviceExtension = *Child;
    (*Child)->Self = Object;
    (*Child)->Pci = TRUE;
    (*Child)->Parent = Parent;
    (*Child)->Bridge = Parent->Bridge;
    (*Child)->BusNumber = Parent->BusNumber;
    InsertTailList(&Parent->Children, &(*Child)->Link);
    return STATUS_SUCCESS;
}

VOID
LbpDeleteChild(PBUS_DEVICE Child)
{
    HOST_CHECK(Bus.Lock.OwnerThread != NULL);
    RemoveEntryList(&Child->Link);
    ++Deleted;
    free(Child->Resources);
    free(Child->Self);
    free(Child);
    LbpAnnounceSlot(&Bus);
}

BOOLEAN LbpAwake(PBUS_DEVICE Device) { HOST_CHECK(Device == &Bridge && Device->Lock.OwnerThread); return Awake; }
VOID LbpReadSlot(PBUS_DEVICE Device) { }
VOID LbpBindFunction(PBUS_DEVICE Device) { }
VOID LbpFindMessages(PBUS_DEVICE Device) { }
NTSTATUS LbpOfferMessages(PBUS_DEVICE Device, PIO_RESOURCE_REQUIREMENTS_LIST *List) { return STATUS_SUCCESS; }
VOID LbpReadPowerAbility(PBUS_DEVICE Device) { }
NTSTATUS LbpWakeFunction(PBUS_DEVICE Device) { return STATUS_SUCCESS; }
NTSTATUS LbpStartMessages(PBUS_DEVICE Device, PCM_RESOURCE_LIST Raw, PCM_RESOURCE_LIST Translated) { return STATUS_SUCCESS; }
NTSTATUS LbpFindFunction(AML_NODE *Root, ULONG Address, AML_NODE **Found) { *Found = NULL; return STATUS_SUCCESS; }
BOOLEAN NTAPI LbpRoute(ULONG Segment, UCHAR Number, UCHAR Device, UCHAR Function, UCHAR Pin, PULONG Gsi, PUCHAR Polarity, PUCHAR Trigger) { return FALSE; }
NTSTATUS LbpRefreshAcpi(PBUS_DEVICE Device) { return STATUS_SUCCESS; }

static FUNCTION *
Plug(ULONG Device, ULONG Number, ULONG Id)
{
    FUNCTION *Function = &Functions[Device][Number];

    memset(Function, 0, sizeof(*Function));
    Function->Present = TRUE;
    Function->Config.VendorID = (USHORT)(Id >> 16);
    Function->Config.DeviceID = (USHORT)Id;
    return Function;
}

static VOID
Range(FUNCTION *Function, ULONG Index, ULONGLONG Address, ULONGLONG Length, ULONG Kind)
{
    ULONG Low = Kind & PCI_ADDRESS_IO_SPACE ? PCI_ADDRESS_IO_ADDRESS_MASK : PCI_ADDRESS_MEMORY_ADDRESS_MASK;

    Function->Masks[Index] = (ULONG)(0 - Length) & Low;
    Function->Config.u.type0.BaseAddresses[Index] = (ULONG)Address | Kind;
    if ((Kind & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT && !(Kind & PCI_ADDRESS_IO_SPACE))
    {
        Function->Masks[Index + 1] = (ULONG)((0 - Length) >> 32);
        Function->Config.u.type0.BaseAddresses[Index + 1] = (ULONG)(Address >> 32);
    }
}

static PBUS_DEVICE
Child(ULONG Device, ULONG Function, BOOLEAN Old)
{
    PLIST_ENTRY Link;

    for (Link = Bus.Children.Flink; Link != &Bus.Children; Link = Link->Flink)
    {
        PBUS_DEVICE Found = CONTAINING_RECORD(Link, BUS_DEVICE, Link);

        if (Found->SlotNumber.u.bits.DeviceNumber == Device && Found->SlotNumber.u.bits.FunctionNumber == Function && !Found->Missing == !Old)
            return Found;
    }
    return NULL;
}

/* What the PnP manager is told is there: a bit for every function, 0.1 is bit 1 and 1.0 is bit 8 */
static ULONGLONG
Relations(VOID)
{
    PDEVICE_RELATIONS List;
    ULONGLONG Slots = 0;
    IRP Irp = {0};
    ULONG Before = References;

    HOST_CHECK(LbpRelations(&Bus, &Irp, BusRelations) == STATUS_SUCCESS);
    HOST_CHECK(!Bus.Lock.OwnerThread);
    List = (PVOID)Irp.IoStatus.Information;
    HOST_CHECK(References - Before == List->Count);
    for (ULONG I = 0; I < List->Count; ++I)
    {
        PBUS_DEVICE Found = List->Objects[I]->DeviceExtension;
        ULONGLONG Bit = 1ULL << (Found->SlotNumber.u.bits.DeviceNumber * 8 + Found->SlotNumber.u.bits.FunctionNumber);

        HOST_CHECK(!(List->Objects[I]->Flags & DO_DEVICE_INITIALIZING));
        HOST_CHECK(Found->Reported && !Found->Missing && !(Slots & Bit));
        Slots |= Bit;
    }
    free(List);
    return Slots;
}

static VOID
Remove(PBUS_DEVICE Device)
{
    HOST_CHECK(Device && Device->Missing);
    if (!Device || !Device->Missing)
        return;
    Bus.Lock.OwnerThread = KeGetCurrentThread();
    LbpDeleteChild(Device);
    Bus.Lock.OwnerThread = NULL;
}

static VOID
StartBus(VOID)
{
    memset(Functions, 0, sizeof(Functions));
    memset(&Bus, 0, sizeof(Bus));
    memset(&Bridge, 0, sizeof(Bridge));
    memset(&ParentPort, 0, sizeof(ParentPort));
    Invalidations = 0;
    Bridge.Pci = TRUE;
    Bridge.BusNumber = 1;
    Bus.Fdo = Bus.Pci = Bus.Started = TRUE;
    Bus.Physical = &BusObject;
    Bus.Bridge = &Bridge;
    Bus.BusNumber = Bus.LastBus = BUS;
    InitializeListHead(&Bus.Children);
    Writes = Deleted = Asked = 0;
    Behind = Deeper = NULL;
    Awake = TRUE;
    Returning = NULL;
}

static VOID
Discover(VOID)
{
    Bus.Lock.OwnerThread = KeGetCurrentThread();
    HOST_CHECK(LbpDiscoverPci(&Bus) == STATUS_SUCCESS);
    for (PLIST_ENTRY Link = Bus.Children.Flink; Link != &Bus.Children; Link = Link->Flink)
        CONTAINING_RECORD(Link, BUS_DEVICE, Link)->Self->Flags &= ~DO_DEVICE_INITIALIZING;
    Bus.Lock.OwnerThread = NULL;
}

static VOID
StopBus(VOID)
{
    Bus.Rescan = FALSE;
    Bus.Lock.OwnerThread = KeGetCurrentThread();
    while (!IsListEmpty(&Bus.Children))
        LbpDeleteChild(CONTAINING_RECORD(Bus.Children.Flink, BUS_DEVICE, Link));
    Bus.Lock.OwnerThread = NULL;
}

static VOID
TestPort(PCI_EXPRESS_DEVICE_TYPE Type)
{
    PPCI_EXPRESS_CAPABILITY Express;

    StartBus();
    Bridge.PciConfig.HeaderType = PCI_BRIDGE_TYPE;
    Bridge.PciConfig.u.type1.SecondaryBus = Bridge.PciConfig.u.type1.SubordinateBus = BUS;
    Bridge.PciConfig.Status = PCI_STATUS_CAPABILITIES_LIST;
    Bridge.PciConfig.u.type1.CapabilitiesPtr = PCI_COMMON_HDR_LENGTH;
    Express = (PVOID)((PUCHAR)&Bridge.PciConfig + PCI_COMMON_HDR_LENGTH);
    Express->Header.CapabilityID = PCI_CAPABILITY_ID_PCI_EXPRESS;
    Express->ExpressCapabilities.CapabilityVersion = 2;
    Express->ExpressCapabilities.DeviceType = Type;
    Plug(7, 0, ID(1));
    Discover();
    HOST_CHECK(Child(7, 0, FALSE) != NULL);
    HOST_CHECK(Relations() == (1ULL << 56));
    Plug(0, 0, ID(1))->Config.HeaderType = PCI_MULTIFUNCTION;
    Plug(0, 7, ID(2));
    HOST_CHECK(Relations() == ((1ULL << 56) | 0x81));
    HOST_CHECK(Child(7, 0, FALSE) != Child(0, 0, FALSE));
    StopBus();
}

static VOID
TestPayload(BOOLEAN Native, ULONG Limit, BOOLEAN Refuse)
{
    PPCI_EXPRESS_CAPABILITY Port, First, Second;
    PPCI_COMMON_CONFIG Config;
    PBUS_DEVICE Device;
    BOOLEAN Lower = Native && Limit < MaxPayload512Bytes;
    ULONG Expected = Lower && !Refuse ? Limit : MaxPayload512Bytes;

    StartBus();
    PortWrites = 0;
    RefusePayload = Refuse;
    Bus.NativeExpress = Bridge.NativeExpress = Native;
    Bridge.Started = TRUE;
    Bridge.Wake.ExpressType = PciExpressRootPort;
    Bridge.PciConfig.HeaderType = PCI_BRIDGE_TYPE;
    Bridge.PciConfig.u.type1.SecondaryBus = Bridge.PciConfig.u.type1.SubordinateBus = BUS;
    Bridge.PciConfig.Status = PCI_STATUS_CAPABILITIES_LIST;
    Bridge.PciConfig.u.type1.CapabilitiesPtr = PCI_COMMON_HDR_LENGTH;
    Port = (PVOID)((PUCHAR)&Bridge.PciConfig + PCI_COMMON_HDR_LENGTH);
    Port->Header.CapabilityID = PCI_CAPABILITY_ID_PCI_EXPRESS;
    Port->ExpressCapabilities.DeviceType = PciExpressRootPort;
    Port->DeviceCapabilities.MaxPayloadSizeSupported = MaxPayload512Bytes;
    Port->DeviceControl.AsUSHORT = 0x1047;
    Port->DeviceStatus.AsUSHORT = 0x000f;
    Config = &Plug(0, 0, ID(1))->Config;
    Config->HeaderType = PCI_MULTIFUNCTION;
    Config->Status = PCI_STATUS_CAPABILITIES_LIST;
    Config->u.type0.CapabilitiesPtr = PCI_COMMON_HDR_LENGTH;
    First = (PVOID)((PUCHAR)Config + PCI_COMMON_HDR_LENGTH);
    First->Header.CapabilityID = PCI_CAPABILITY_ID_PCI_EXPRESS;
    First->DeviceCapabilities.MaxPayloadSizeSupported = MaxPayload512Bytes;
    First->DeviceControl.AsUSHORT = 0x2040;
    Config = &Plug(0, 1, ID(2))->Config;
    Config->Status = PCI_STATUS_CAPABILITIES_LIST;
    Config->u.type0.CapabilitiesPtr = PCI_COMMON_HDR_LENGTH;
    Second = (PVOID)((PUCHAR)Config + PCI_COMMON_HDR_LENGTH);
    Second->Header.CapabilityID = PCI_CAPABILITY_ID_PCI_EXPRESS;
    Second->DeviceCapabilities.MaxPayloadSizeSupported = Limit;
    Discover();
    HOST_CHECK(PortWrites == Lower && !Bridge.Lock.OwnerThread);
    HOST_CHECK(Port->DeviceControl.AsUSHORT == (0x1007 | (Expected << 5)));
    HOST_CHECK(Port->DeviceStatus.AsUSHORT == 0x000f);
    HOST_CHECK(First->DeviceControl.AsUSHORT == 0x2040 && !Second->DeviceControl.AsUSHORT);
    HOST_CHECK(Relations() == 3);
    Device = Child(0, 0, FALSE);
    HOST_CHECK(Device && NT_SUCCESS(LbpConfigurePci(Device, NULL, NULL)));
    HOST_CHECK(First->DeviceControl.AsUSHORT == (0x2000 | (Expected << 5)));
    if (Device)
        Device->Started = TRUE;
    Config = &Plug(0, 2, ID(3))->Config;
    Config->Status = PCI_STATUS_CAPABILITIES_LIST;
    Config->u.type0.CapabilitiesPtr = PCI_COMMON_HDR_LENGTH;
    Config->DeviceSpecific[0] = PCI_CAPABILITY_ID_PCI_EXPRESS;
    HOST_CHECK(Relations() == 7);
    HOST_CHECK(PortWrites == Lower && Port->DeviceControl.MaxPayloadSize == Expected);
    HOST_CHECK(First->DeviceControl.MaxPayloadSize == Expected);
    StopBus();
}

static VOID
TestSwitchPayload(VOID)
{
    PPCI_EXPRESS_CAPABILITY Port, Endpoint;
    PPCI_COMMON_CONFIG Config;
    PBUS_DEVICE Device;

    StartBus();
    PortWrites = 0;
    RefusePayload = FALSE;
    Bus.NativeExpress = Bridge.NativeExpress = Bridge.Started = TRUE;
    Bridge.Wake.ExpressType = PciExpressDownstreamSwitchPort;
    Bridge.PciConfig.HeaderType = PCI_BRIDGE_TYPE;
    Bridge.PciConfig.u.type1.SecondaryBus = Bridge.PciConfig.u.type1.SubordinateBus = BUS;
    Bridge.PciConfig.Status = PCI_STATUS_CAPABILITIES_LIST;
    Bridge.PciConfig.u.type1.CapabilitiesPtr = PCI_COMMON_HDR_LENGTH;
    Port = (PVOID)Bridge.PciConfig.DeviceSpecific;
    Port->Header.CapabilityID = PCI_CAPABILITY_ID_PCI_EXPRESS;
    Port->ExpressCapabilities.DeviceType = PciExpressDownstreamSwitchPort;
    Port->DeviceCapabilities.MaxPayloadSizeSupported = MaxPayload512Bytes;
    Port->DeviceControl.AsUSHORT = 0x0047;
    Discover();
    HOST_CHECK(!Relations());
    Config = &Plug(0, 0, ID(1))->Config;
    Config->Status = PCI_STATUS_CAPABILITIES_LIST;
    Config->u.type0.CapabilitiesPtr = PCI_COMMON_HDR_LENGTH;
    Endpoint = (PVOID)Config->DeviceSpecific;
    Endpoint->Header.CapabilityID = PCI_CAPABILITY_ID_PCI_EXPRESS;
    Endpoint->DeviceCapabilities.MaxPayloadSizeSupported = MaxPayload128Bytes;
    Endpoint->DeviceControl.AsUSHORT = 0x0010;
    HOST_CHECK(Relations() == 1);
    Device = Child(0, 0, FALSE);
    HOST_CHECK(Device && NT_SUCCESS(LbpConfigurePci(Device, NULL, NULL)));
    HOST_CHECK(Relations() == 1 && Child(0, 0, FALSE) == Device);
    HOST_CHECK(Bridge.Started && !PortWrites && Port->DeviceControl.AsUSHORT == 0x0047);
    HOST_CHECK(Endpoint->DeviceControl.AsUSHORT == 0x0010);
    StopBus();
}

static VOID
TestSlotBounce(VOID)
{
    PBUS_DEVICE Old;

    StartBus();
    Plug(0, 0, ID(1));
    Discover();
    HOST_CHECK(Relations() == 1);
    Old = Child(0, 0, FALSE);
    Bus.Lock.OwnerThread = KeGetCurrentThread();
    LbpEmptySlot(&Bus);
    Bus.Lock.OwnerThread = NULL;
    HOST_CHECK(Old && Old->Absent && !Old->Missing);
    HOST_CHECK(!Relations() && Old->Missing && Bus.Rescan);
    Remove(Old);
    HOST_CHECK(Asked == 1 && Deleted == 1 && !Bus.Rescan);
    HOST_CHECK(Relations() == 1 && Child(0, 0, FALSE));
    StopBus();

    StartBus();
    Plug(0, 0, ID(1));
    Discover();
    Bus.Lock.OwnerThread = KeGetCurrentThread();
    LbpEmptySlot(&Bus);
    Bus.Lock.OwnerThread = NULL;
    HOST_CHECK(Deleted == 1 && IsListEmpty(&Bus.Children));
    Bridge.SlotBlocked = TRUE;
    HOST_CHECK(!Relations());
    WriteRelease(&Bridge.NativeSlot, TRUE);
    Discover();
    HOST_CHECK(IsListEmpty(&Bus.Children));
    Bridge.SlotBlocked = FALSE;
    Retries = 3;
    HOST_CHECK(Relations() == 1);
    HOST_CHECK(Bus.HotPlugged);
    HOST_CHECK(!Retries && Delays == 3);
    Retries = Delays = 0;
    StopBus();
}

static VOID
TestPlug(VOID)
{
    PBUS_DEVICE First, Second;

    StartBus();
    Plug(1, 0, ID(1));
    Plug(2, 0, ID(2))->Config.HeaderType = PCI_MULTIFUNCTION;
    Plug(2, 3, ID(3));
    Discover();
    HOST_CHECK(Relations() == 0x090100);
    First = Child(1, 0, FALSE);

    /* One more, and one more function of a device that is there */
    Plug(5, 0, ID(5));
    Plug(2, 1, ID(4));
    HOST_CHECK(Relations() == 0x0100000B0100);
    HOST_CHECK(Child(1, 0, FALSE) == First);
    HOST_CHECK(Relations() == 0x0100000B0100);

    /* A device with all its functions is pulled out */
    memset(Functions[2], 0, sizeof(Functions[2]));
    HOST_CHECK(Relations() == 0x010000000100);
    HOST_CHECK(Child(2, 0, TRUE) && Child(2, 1, TRUE) && Child(2, 3, TRUE) && !Child(2, 0, FALSE));
    Remove(Child(2, 0, TRUE));
    Remove(Child(2, 1, TRUE));
    Remove(Child(2, 3, TRUE));
    HOST_CHECK(!Asked);

    /* Another model takes the place of the first at once */
    Plug(1, 0, ID(9));
    HOST_CHECK(Relations() == 0x010000000100);
    HOST_CHECK(Child(1, 0, TRUE) == First);
    Second = Child(1, 0, FALSE);
    HOST_CHECK(Second && Second->PciConfig.DeviceID == 9);

    /* The same model would have the name of the one that is not removed yet, so it waits for that */
    Plug(1, 0, ID(1));
    HOST_CHECK(Relations() == 0x010000000000);
    HOST_CHECK(Second->Missing && !Asked);
    Remove(First);
    HOST_CHECK(Asked == 1);
    HOST_CHECK(Relations() == 0x010000000100);
    Remove(Second);
    HOST_CHECK(Asked == 1);
    HOST_CHECK(Relations() == 0x010000000100);
    HOST_CHECK(Child(1, 0, FALSE)->PciConfig.DeviceID == 1);
    StopBus();
}

/* A function that does not answer was not always pulled out */
static VOID
TestSilence(VOID)
{
    StartBus();
    Plug(1, 0, ID(1));
    Plug(2, 0, ID(2));
    Discover();
    HOST_CHECK(Relations() == 0x010100);

    Child(1, 0, FALSE)->PowerLost = TRUE;
    Functions[1][0].Present = FALSE;
    HOST_CHECK(Relations() == 0x010100);
    Functions[1][0].Present = TRUE;
    Child(1, 0, FALSE)->PowerLost = FALSE;

    Returning = &Functions[2][0];
    Returning->Present = FALSE;
    HOST_CHECK(Relations() == 0x010100);
    Returning = NULL;

    /* Nothing can be said about a bus whose bridge sleeps */
    Awake = FALSE;
    Functions[1][0].Present = Functions[2][0].Present = FALSE;
    HOST_CHECK(Relations() == 0x010100);
    Awake = TRUE;
    HOST_CHECK(Relations() == 0);
    StopBus();
}

/* After a sleep a port has no bus numbers until its own request, and _WAK may ask for a scan before that */
static VOID
TestResume(VOID)
{
    StartBus();
    Plug(1, 0, ID(1));
    Discover();
    HOST_CHECK(Relations() == 0x0100);
    Bridge.Idle.Saved = Bridge.Idle.Slept = TRUE;
    Functions[1][0].Present = FALSE;
    HOST_CHECK(Relations() == 0x0100);
    HOST_CHECK(Child(1, 0, FALSE) && !Child(1, 0, FALSE)->Absent && Bridge.Idle.ScanSkipped);
    Bridge.Idle.Saved = Bridge.Idle.Slept = Bridge.Idle.ScanSkipped = FALSE;
    Functions[1][0].Present = TRUE;
    HOST_CHECK(Relations() == 0x0100 && !Bridge.Idle.ScanSkipped);
    StopBus();
}

/* A function whose registers cannot be written does not take the others with it */
static VOID
TestBroken(VOID)
{
    StartBus();
    Plug(1, 0, ID(1));
    Plug(2, 0, ID(2))->Mute = TRUE;
    Plug(3, 0, ID(3));
    Discover();
    HOST_CHECK(Relations() == 0x01000100);
    Plug(4, 0, ID(4))->Mute = TRUE;
    Plug(5, 0, ID(5));
    HOST_CHECK(Relations() == 0x010001000100);
    StopBus();
}

static PIO_RESOURCE_DESCRIPTOR
Take(PIO_RESOURCE_REQUIREMENTS_LIST List, PULONG At)
{
    static IO_RESOURCE_DESCRIPTOR None;

    HOST_CHECK(List && *At < List->List->Count);
    return List && *At < List->List->Count ? &List->List->Descriptors[(*At)++] : &None;
}

static VOID
Next(PIO_RESOURCE_REQUIREMENTS_LIST List, PULONG At, UCHAR Option, UCHAR Type, USHORT Flags, ULONGLONG Length, ULONGLONG Alignment,
     ULONGLONG Minimum, ULONGLONG Maximum)
{
    PIO_RESOURCE_DESCRIPTOR Found = Take(List, At);
    ULONGLONG First, Last, Unit;

    HOST_CHECK(Found->Option == Option && Found->Type == Type && Found->ShareDisposition == CmResourceShareDeviceExclusive);
    HOST_CHECK_MSG(Found->Flags == Flags, "flags %x, not %x", Found->Flags, Flags);
    HOST_CHECK(RtlIoDecodeMemIoResource(Found, &Unit, &First, &Last) == Length && Unit == Alignment && First == Minimum && Last == Maximum);
}

static ULONG
Private(PIO_RESOURCE_REQUIREMENTS_LIST List, PULONG At)
{
    PIO_RESOURCE_DESCRIPTOR Found = Take(List, At);

    HOST_CHECK(Found->Type == CmResourceTypeDevicePrivate && !Found->Option);
    return Found->u.DevicePrivate.Data[1];
}

#define MEMORY CM_RESOURCE_MEMORY_BAR
#define PORT (CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_16_BIT_DECODE | CM_RESOURCE_PORT_POSITIVE_DECODE | CM_RESOURCE_PORT_BAR)

/* The kinds of ranges, without a place and with one (what Windows 11 offers for the same registers) */
static VOID
TestOffer(VOID)
{
    PIO_RESOURCE_REQUIREMENTS_LIST List;
    PCM_RESOURCE_LIST Boot;
    ULONG_PTR Information;
    FUNCTION *Function;
    PBUS_DEVICE Device;
    ULONG At = 0;

    StartBus();
    Function = Plug(1, 0, ID(1));
    Range(Function, 0, 0, 0x1000, PCI_TYPE_32BIT);
    Range(Function, 1, 0, 0x100, PCI_ADDRESS_IO_SPACE);
    Range(Function, 2, 0, 0x4000000, WIDE);
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(LbpQueryResources(Device, FALSE, &Information) == STATUS_SUCCESS && !Information);
    HOST_CHECK(LbpQueryResources(Device, TRUE, &Information) == STATUS_SUCCESS && Information);
    List = (PVOID)Information;
    HOST_CHECK(List && List->AlternativeLists == 1 && List->InterfaceType == PCIBus && List->BusNumber == BUS && List->SlotNumber == 1);
    Next(List, &At, IO_RESOURCE_PREFERRED, CmResourceTypeMemory, MEMORY, 0x1000, 0x1000, 0, MAXULONG);
    HOST_CHECK(Private(List, &At) == 0);
    Next(List, &At, IO_RESOURCE_PREFERRED, CmResourceTypePort, PORT, 0x100, 0x100, 0, MAXULONG);
    HOST_CHECK(Private(List, &At) == 1);
    Next(List, &At, IO_RESOURCE_PREFERRED, CmResourceTypeMemory, MEMORY | CM_RESOURCE_MEMORY_PREFETCHABLE, 0x4000000, 0x4000000, 0, MAXULONGLONG);
    HOST_CHECK(Private(List, &At) == 2);
    HOST_CHECK(List && At == List->List->Count);
    free(List);
    StopBus();

    StartBus();
    Function = Plug(1, 0, ID(1));
    Range(Function, 0, 0x81000000, 0x1000, PCI_TYPE_32BIT);
    Range(Function, 1, 0x6000, 0x100, PCI_ADDRESS_IO_SPACE);
    Range(Function, 4, 0x3810000000000, 0x200000000, WIDE);
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(LbpQueryResources(Device, FALSE, &Information) == STATUS_SUCCESS && Information);
    Boot = (PVOID)Information;
    HOST_CHECK(Boot->List->PartialResourceList.Count == 3);
    HOST_CHECK(Boot->List->PartialResourceList.PartialDescriptors[0].Flags == MEMORY);
    HOST_CHECK(Boot->List->PartialResourceList.PartialDescriptors[1].Flags == PORT);
    HOST_CHECK(Boot->List->PartialResourceList.PartialDescriptors[2].Type == CmResourceTypeMemoryLarge);
    free(Boot);
    HOST_CHECK(LbpQueryResources(Device, TRUE, &Information) == STATUS_SUCCESS && Information);
    List = (PVOID)Information;
    At = 0;
    Next(List, &At, IO_RESOURCE_PREFERRED, CmResourceTypeMemory, MEMORY, 0x1000, 1, 0x81000000, 0x81000FFF);
    Next(List, &At, IO_RESOURCE_ALTERNATIVE, CmResourceTypeMemory, MEMORY, 0x1000, 0x1000, 0, MAXULONG);
    HOST_CHECK(Private(List, &At) == 0);
    Next(List, &At, IO_RESOURCE_PREFERRED, CmResourceTypePort, PORT, 0x100, 1, 0x6000, 0x60FF);
    Next(List, &At, IO_RESOURCE_ALTERNATIVE, CmResourceTypePort, PORT, 0x100, 0x100, 0, MAXULONG);
    HOST_CHECK(Private(List, &At) == 1);
    Next(List, &At, IO_RESOURCE_PREFERRED, CmResourceTypeMemoryLarge, MEMORY | CM_RESOURCE_MEMORY_PREFETCHABLE | CM_RESOURCE_MEMORY_LARGE_40,
         0x200000000, 0x200000000, 0x3810000000000, 0x38101FFFFFFFF);
    Next(List, &At, IO_RESOURCE_ALTERNATIVE, CmResourceTypeMemoryLarge, MEMORY | CM_RESOURCE_MEMORY_PREFETCHABLE | CM_RESOURCE_MEMORY_LARGE_40,
         0x200000000, 0x200000000, 0, MAXULONGLONG);
    HOST_CHECK(Private(List, &At) == 4);
    HOST_CHECK(List && At == List->List->Count);
    free(List);
    StopBus();
}

typedef struct
{
    ULONG Index;
    UCHAR Type;
    ULONGLONG Start, Length;
} PLACE;

static NTSTATUS
Start(PBUS_DEVICE Device, const PLACE *Places, ULONG Count)
{
    PCM_RESOURCE_LIST List = calloc(1, sizeof(*List) + 2 * Count * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR));
    PCM_PARTIAL_RESOURCE_DESCRIPTOR At = List->List->PartialResourceList.PartialDescriptors;
    NTSTATUS Status;

    List->Count = 1;
    List->List->PartialResourceList.Count = 2 * Count;
    for (ULONG I = 0; I < Count; ++I, At += 2)
    {
        if (Places[I].Type != CmResourceTypeNull)
            HOST_CHECK(NT_SUCCESS(RtlCmEncodeMemIoResource(At, Places[I].Type, Places[I].Length, Places[I].Start)));
        At[1].Type = CmResourceTypeDevicePrivate;
        At[1].u.DevicePrivate.Data[0] = 1;
        At[1].u.DevicePrivate.Data[1] = Places[I].Index;
    }
    Status = LbpConfigurePci(Device, List, NULL);
    free(List);
    return Status;
}

static VOID
TestPlace(VOID)
{
    static const PLACE Low[] = {{0, CmResourceTypeMemory, 0x811FC000, 0x1000}, {1, CmResourceTypePort, 0xF000, 0x100},
                                {2, CmResourceTypeMemory, 0x381000000000, 0x4000000}};
    static const PLACE Without[] = {{0, CmResourceTypeMemory, 0x811FC000, 0x1000}, {1, CmResourceTypeNull, 0, 0},
                                    {2, CmResourceTypeMemory, 0x381000000000, 0x4000000}};
    static const PLACE Wrong[] = {{0, CmResourceTypeMemory, 0x811FC800, 0x1000}, {0, CmResourceTypeMemory, 0x811FC000, 0x2000},
                                  {0, CmResourceTypeMemory, 0x100000000, 0x1000}, {0, CmResourceTypePort, 0x6000, 0x1000},
                                  {3, CmResourceTypeMemory, 0x811FC000, 0x1000}, {MAXULONG, CmResourceTypeMemory, 0x811FC000, 0x1000}};
    PLACE Moved[RTL_NUMBER_OF(Low)];
    PCM_PARTIAL_RESOURCE_LIST Boot;
    ULONG_PTR Information;
    FUNCTION *Function;
    PBUS_DEVICE Device;
    ULONG Registers[PCI_TYPE0_ADDRESSES], At = 0;

    StartBus();
    Function = Plug(1, 0, ID(1));
    Range(Function, 0, 0, 0x1000, PCI_TYPE_32BIT);
    Range(Function, 1, 0, 0x100, PCI_ADDRESS_IO_SPACE);
    Range(Function, 2, 0, 0x4000000, WIDE);
    Discover();
    HOST_CHECK(Relations() == 0x100);
    Device = Child(1, 0, FALSE);
    for (ULONG I = 0; I < RTL_NUMBER_OF(Wrong); ++I)
    {
        Writes = 0;
        HOST_CHECK_MSG(Start(Device, &Wrong[I], 1) == STATUS_INVALID_PARAMETER, "place %u", (unsigned)I);
        HOST_CHECK(!Writes);
    }

    HOST_CHECK(Start(Device, Without, RTL_NUMBER_OF(Without)) == STATUS_SUCCESS);
    HOST_CHECK(Function->Config.Command == (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT));
    HOST_CHECK(Function->Config.u.type0.BaseAddresses[1] == PCI_ADDRESS_IO_SPACE);
    HOST_CHECK(Start(Device, Low, RTL_NUMBER_OF(Low)) == STATUS_SUCCESS);
    HOST_CHECK(Function->Config.Command == (DECODES | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT));
    HOST_CHECK(Function->Config.u.type0.BaseAddresses[0] == 0x811FC000);
    HOST_CHECK(Function->Config.u.type0.BaseAddresses[1] == (0xF000 | PCI_ADDRESS_IO_SPACE));
    HOST_CHECK(Function->Config.u.type0.BaseAddresses[2] == WIDE && Function->Config.u.type0.BaseAddresses[3] == 0x3810);
    /* What comes back after the function lost its power */
    HOST_CHECK(!memcmp(Device->PciConfig.u.type0.BaseAddresses, Function->Config.u.type0.BaseAddresses, sizeof(Registers)));

    HOST_CHECK(LbpQueryResources(Device, FALSE, &Information) == STATUS_SUCCESS && Information);
    if (Information)
    {
        Boot = &((PCM_RESOURCE_LIST)Information)->List->PartialResourceList;
        HOST_CHECK(Boot->Count == 3);
        HOST_CHECK(Boot->PartialDescriptors[0].Type == CmResourceTypeMemory && Boot->PartialDescriptors[0].u.Memory.Start.QuadPart == 0x811FC000);
        HOST_CHECK(Boot->PartialDescriptors[1].Type == CmResourceTypePort && Boot->PartialDescriptors[1].u.Port.Start.QuadPart == 0xF000);
        HOST_CHECK(Boot->PartialDescriptors[2].u.Memory.Start.QuadPart == 0x381000000000 && Boot->PartialDescriptors[2].u.Memory.Length == 0x4000000);
    }
    free((PVOID)Information);
    /* It still asks for any place, as the firmware never gave it one */
    HOST_CHECK(LbpQueryResources(Device, TRUE, &Information) == STATUS_SUCCESS && Information);
    Next((PVOID)Information, &At, IO_RESOURCE_PREFERRED, CmResourceTypeMemory, MEMORY, 0x1000, 0x1000, 0, MAXULONG);
    HOST_CHECK(Private((PVOID)Information, &At) == 0);
    free((PVOID)Information);

    /* A function that stays where it is keeps decoding */
    Writes = 0;
    HOST_CHECK(Start(Device, Low, RTL_NUMBER_OF(Low)) == STATUS_SUCCESS && !Writes);

    /* One that does not take its new place keeps the old one */
    memcpy(Registers, Function->Config.u.type0.BaseAddresses, sizeof(Registers));
    memcpy(Moved, Low, sizeof(Low));
    Moved[0].Start = 0x81000000;
    Function->Stuck = TRUE;
    HOST_CHECK(Start(Device, Moved, RTL_NUMBER_OF(Moved)) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(!memcmp(Registers, Function->Config.u.type0.BaseAddresses, sizeof(Registers)));
    HOST_CHECK(!(Function->Config.Command & DECODES));
    Function->Stuck = FALSE;
    HOST_CHECK(Start(Device, Low, RTL_NUMBER_OF(Low)) == STATUS_SUCCESS);
    HOST_CHECK(Function->Config.Command == (DECODES | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT));
    HOST_CHECK(Start(Device, Moved, RTL_NUMBER_OF(Moved)) == STATUS_SUCCESS);
    HOST_CHECK(Function->Config.u.type0.BaseAddresses[0] == 0x81000000 && Function->Config.Command == (DECODES | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT));

    /* Its registers belong to whoever is in the slot now */
    Function->Present = FALSE;
    HOST_CHECK(Relations() == 0);
    Function = Plug(1, 0, ID(7));
    Range(Function, 0, 0x82000000, 0x1000, PCI_TYPE_32BIT);
    Writes = 0;
    HOST_CHECK(!Deleted && Child(1, 0, TRUE) == Device && Device->Absent &&
               Start(Device, Low, RTL_NUMBER_OF(Low)) != STATUS_SUCCESS && !Writes);
    HOST_CHECK(Function->Config.u.type0.BaseAddresses[0] == 0x82000000);
    StopBus();
}

/* The debugger's device is never moved */
static VOID
TestDebugger(VOID)
{
    PIO_RESOURCE_REQUIREMENTS_LIST List;
    ULONG_PTR Information;
    FUNCTION *Function;
    ULONG At = 0;

    StartBus();
    Function = Plug(1, 0, ID(1));
    Range(Function, 0, 0x81000000, 0x1000, PCI_TYPE_32BIT);
    LbpDebuggers[0].Bus = BUS;
    LbpDebuggers[0].Slot = (PCI_SLOT_NUMBER){.u.bits.DeviceNumber = 1};
    LbpDebuggerCount = 1;
    Discover();
    HOST_CHECK(LbpQueryResources(Child(1, 0, FALSE), TRUE, &Information) == STATUS_SUCCESS && Information);
    List = (PVOID)Information;
    Next(List, &At, IO_RESOURCE_PREFERRED, CmResourceTypeMemory, MEMORY, 0x1000, 1, 0x81000000, 0x81000FFF);
    HOST_CHECK(Private(List, &At) == 0);
    HOST_CHECK(List && At == List->List->Count);
    free(List);
    LbpDebuggerCount = 0;
    StopBus();
}

static BOOLEAN Screen;

BOOLEAN NTAPI
InbvGetGopPciLocation(PULONG Segment, PULONG Number, PULONG Address)
{
    *Segment = 0;
    *Number = BUS;
    *Address = 1u << 16;
    return Screen;
}

BOOLEAN NTAPI
InbvGetGopFrameBufferInfo(PLOADER_PARAMETER_FRAMEBUFFER Info)
{
    RtlZeroMemory(Info, sizeof(*Info));
    Info->FrameBufferBase.QuadPart = 0x81000000;
    Info->FrameBufferSize = 0x384000;
    return Screen;
}

static VOID
TestScreen(VOID)
{
    ULONG_PTR Information = 0;
    PIO_RESOURCE_REQUIREMENTS_LIST List;
    PBUS_DEVICE Device;
    FUNCTION *Function;

    StartBus();
    Function = Plug(1, 0, ID(1));
    Range(Function, 0, 0x81000000, 0x1000000, PCI_TYPE_32BIT | PCI_ADDRESS_MEMORY_PREFETCHABLE);
    Range(Function, 1, 0x83000000, 0x10000, PCI_TYPE_32BIT);
    Function->Config.Command = PCI_ENABLE_MEMORY_SPACE;
    Screen = TRUE;
    LbpLocateDebugger();
    Writes = 0;
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(Device && Writes && Device->RangeCount == 2);
    HOST_CHECK(Device && Device->Resources->List->PartialResourceList.Count == 2);
    HOST_CHECK(Device && LbpQueryResources(Device, TRUE, &Information) == STATUS_SUCCESS && Information);
    List = (PVOID)Information;
    if (List)
    {
        const PLACE Move = {0, CmResourceTypeMemory, 0x85000000, 0x1000000};
        ULONG At = 0;

        Next(List, &At, IO_RESOURCE_PREFERRED, CmResourceTypeMemory, MEMORY | CM_RESOURCE_MEMORY_PREFETCHABLE, 0x1000000, 1, 0x81000000, 0x81FFFFFF);
        Next(List, &At, IO_RESOURCE_ALTERNATIVE, CmResourceTypeMemory, MEMORY | CM_RESOURCE_MEMORY_PREFETCHABLE, 0x1000000, 0x1000000, 0, MAXULONG);
        HOST_CHECK(Private(List, &At) == 0);
        Next(List, &At, IO_RESOURCE_PREFERRED, CmResourceTypeMemory, MEMORY, 0x10000, 1, 0x83000000, 0x8300FFFF);
        Next(List, &At, IO_RESOURCE_ALTERNATIVE, CmResourceTypeMemory, MEMORY, 0x10000, 0x10000, 0, MAXULONG);
        HOST_CHECK(Private(List, &At) == 1 && At == List->List->Count);
        Writes = 0;
        HOST_CHECK(Start(Device, &Move, 1) == STATUS_DEVICE_CONFIGURATION_ERROR && !Writes);
        HOST_CHECK(Function->Config.Command == PCI_ENABLE_MEMORY_SPACE);
        HOST_CHECK(Function->Config.u.type0.BaseAddresses[0] == (0x81000000 | PCI_ADDRESS_MEMORY_PREFETCHABLE));
        free(List);
    }
    Screen = FALSE;
    LbpLocateDebugger();
    StopBus();
}

static FUNCTION *
Port(ULONG Slot, UCHAR First, UCHAR Last)
{
    FUNCTION *Function = Plug(Slot, 0, ID(10 + Slot));
    PPCI_COMMON_CONFIG Config = &Function->Config;

    Config->BaseClass = PCI_CLASS_BRIDGE_DEV;
    Config->SubClass = PCI_SUBCLASS_BR_PCI_TO_PCI;
    Config->HeaderType = PCI_BRIDGE_TYPE;
    Config->u.type1.PrimaryBus = BUS;
    Config->u.type1.SecondaryBus = First;
    Config->u.type1.SubordinateBus = Last;
    Config->u.type1.SecondaryLatency = 0x40;
    Config->u.type1.PrefetchBase = 0xFFF1;
    Config->u.type1.PrefetchLimit = 1;
    Config->u.type1.IOBase = 0xF0;
    Config->u.type1.MemoryBase = 0xFFF0;
    return Function;
}

static VOID
CheckNumber(ULONG Slot, PBOOLEAN Used)
{
    PBUS_DEVICE Device = Child(Slot, 0, FALSE);
    PPCI_COMMON_CONFIG Config = &Functions[Slot][0].Config;
    ULONG First = Config->u.type1.SecondaryBus, Last = Config->u.type1.SubordinateBus;

    HOST_CHECK(Device && LbpConfigurePci(Device, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Config->u.type1.PrimaryBus == BUS && Config->u.type1.SecondaryLatency == 0x40);
    HOST_CHECK(First > BUS && First <= Last && Last <= Bus.LastBus);
    HOST_CHECK(Device && Device->PciConfig.u.type1.SecondaryBus == First && Device->PciConfig.u.type1.SubordinateBus == Last);
    for (ULONG I = First; I <= Last; ++I)
    {
        HOST_CHECK(!Used[I]);
        Used[I] = TRUE;
    }
}

static VOID
TestNumbers(VOID)
{
    BOOLEAN Used[256] = {0};
    FUNCTION *Good;
    PCI_COMMON_CONFIG Before;
    ULONG Changes;

    StartBus();
    Bus.LastBus = 9;
    Port(0, 0, 0)->Config.u.type1.PrimaryBus = 0;
    Good = Port(1, 5, 6);
    Good->Config.Command = DECODES | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT;
    Good->Config.u.type1.MemoryBase = 0x8100;
    Good->Config.u.type1.MemoryLimit = 0x81F0;
    Good->Config.u.type1.IOBase = 0x40;
    Good->Config.u.type1.IOLimit = 0x50;
    Before = Good->Config;
    Port(2, 6, 8);
    Port(3, 9, 10);
    Port(4, 7, 4);
    Plug(5, 0, ID(5));
    Discover();
    CheckNumber(1, Used);
    HOST_CHECK(!memcmp(&Before, &Good->Config, sizeof(Before)));
    CheckNumber(0, Used);
    CheckNumber(2, Used);
    CheckNumber(3, Used);
    CheckNumber(4, Used);
    HOST_CHECK(Relations() == 0x010101010101ULL);
    Changes = Writes;
    HOST_CHECK(Relations() == 0x010101010101ULL && Writes == Changes);
    Port(6, 0, 0);
    HOST_CHECK(Relations() == 0x01010101010101ULL);
    HOST_CHECK(Child(6, 0, FALSE) && LbpConfigurePci(Child(6, 0, FALSE), NULL, NULL) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(!Functions[6][0].Config.Command);
    HOST_CHECK(LbpConfigurePci(Child(5, 0, FALSE), NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(!memcmp(&Before, &Good->Config, sizeof(Before)));
    StopBus();

    StartBus();
    Bus.LastBus = MAXUCHAR;
    Port(2, BUS + 1, MAXUCHAR - 1);
    Discover();
    HOST_CHECK(Relations() == 0x10000);
    Port(1, 0, 0);
    HOST_CHECK(Relations() == 0x10100);
    HOST_CHECK(Functions[1][0].Config.u.type1.SecondaryBus == MAXUCHAR);
    HOST_CHECK(Functions[1][0].Config.u.type1.SubordinateBus == MAXUCHAR);
    Functions[1][0].Present = FALSE;
    HOST_CHECK(Relations() == 0x10000);
    Remove(Child(1, 0, TRUE));
    Port(3, 5, 10);
    HOST_CHECK(Relations() == 0x01010000);
    HOST_CHECK(Functions[3][0].Config.u.type1.SecondaryBus == MAXUCHAR);
    HOST_CHECK(Functions[2][0].Config.u.type1.SubordinateBus == MAXUCHAR - 1);
    StopBus();

    StartBus();
    Bus.LastBus = BUS + 1;
    Port(1, 0, 0)->Refuse = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.PrimaryBus);
    Port(2, 0, 0);
    Discover();
    HOST_CHECK(Child(1, 0, FALSE) && LbpConfigurePci(Child(1, 0, FALSE), NULL, NULL) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(!Functions[1][0].Config.Command && !Functions[1][0].Config.u.type1.SecondaryBus);
    HOST_CHECK(Functions[2][0].Config.u.type1.SecondaryBus == BUS + 1);
    StopBus();
}

static VOID
TestBusReadback(VOID)
{
    StartBus();
    Bus.LastBus = BUS + 1;
    Port(1, 0, 0)->LoseBusRead = TRUE;
    Port(2, 0, 0);
    Discover();
    HOST_CHECK(LbpConfigurePci(Child(1, 0, FALSE), NULL, NULL) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(Functions[1][0].Config.u.type1.SecondaryBus == 0);
    HOST_CHECK(Functions[2][0].Config.u.type1.SecondaryBus == BUS + 1);
    StopBus();
}

static VOID
TestWindows(VOID)
{
    union { CM_RESOURCE_LIST List; UCHAR Room[sizeof(CM_RESOURCE_LIST) + 2 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)]; } Assigned = {0};
    PCM_PARTIAL_RESOURCE_LIST List = &Assigned.List.List->PartialResourceList;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = List->PartialDescriptors;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests;
    ULONG_PTR Information = 0;
    ULONG Windows = 0;
    FUNCTION *PortDevice;
    PBUS_DEVICE Device;
    PPCI_COMMON_CONFIG Config;

    StartBus();
    Bus.LastBus = BUS + 1;
    PortDevice = Port(0, 0, 0);
    Config = &PortDevice->Config;
    Behind = Plug(0, 1, ID(21));
    Range(Behind, 0, 0, 0x200000, PCI_TYPE_32BIT);
    Range(Behind, 1, 0, 0x100, PCI_ADDRESS_IO_SPACE);
    Range(Behind, 2, 0, 0x4000000, WIDE);
    Discover();
    Device = Child(0, 0, FALSE);
    if (!Device)
    {
        HOST_CHECK_MSG(FALSE, "the new bridge was not enumerated");
        StopBus();
        return;
    }
    HOST_CHECK(LbpQueryResources(Device, FALSE, &Information) == STATUS_SUCCESS && !Information);
    HOST_CHECK(LbpQueryResources(Device, TRUE, &Information) == STATUS_SUCCESS && Information);
    Requests = (PVOID)Information;
    for (ULONG I = 0; Requests && I < Requests->List->Count; ++I)
    {
        PIO_RESOURCE_DESCRIPTOR Request = &Requests->List->Descriptors[I];
        ULONGLONG First, Last, Unit, Length;

        if (!LbpIsWindow(Request->Type, Request->Flags))
            continue;
        Length = RtlIoDecodeMemIoResource(Request, &Unit, &First, &Last);
        if (Request->Type == CmResourceTypePort)
        {
            HOST_CHECK(Length == 0x1000 && Unit == Length && Last == MAXUSHORT);
            Windows |= 1;
        }
        else if (Request->Flags & CM_RESOURCE_MEMORY_PREFETCHABLE)
        {
            HOST_CHECK(Length == 0x4000000 && Unit == Length && Last == MAXULONGLONG);
            Windows |= 2;
        }
        else
        {
            HOST_CHECK(Length == 0x200000 && Unit == Length && Last == MAXULONG);
            Windows |= 4;
        }
    }
    HOST_CHECK(Windows == 7);
    free(Requests);
    Assigned.List.Count = 1;
    List->Count = 3;
    Item[0].Flags = CM_RESOURCE_MEMORY_WINDOW_DECODE;
    Item[1].Flags = CM_RESOURCE_MEMORY_WINDOW_DECODE | CM_RESOURCE_MEMORY_PREFETCHABLE;
    Item[2].Flags = CM_RESOURCE_PORT_WINDOW_DECODE | CM_RESOURCE_PORT_IO;
    HOST_CHECK(NT_SUCCESS(RtlCmEncodeMemIoResource(&Item[0], CmResourceTypeMemory, 0x200000, 0x82000000)));
    HOST_CHECK(NT_SUCCESS(RtlCmEncodeMemIoResource(&Item[1], CmResourceTypeMemory, 0x4000000, 0x38000C000000)));
    HOST_CHECK(NT_SUCCESS(RtlCmEncodeMemIoResource(&Item[2], CmResourceTypePort, 0x1000, 0x5000)));
    PortDevice->Refuse = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.PrefetchBaseUpper32);
    HOST_CHECK(LbpConfigurePci(Device, &Assigned.List, NULL) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(!(Config->Command & DECODES));
    HOST_CHECK(Config->u.type1.MemoryBase == 0xFFF0 && Config->u.type1.PrefetchBase == 0xFFF1);
    PortDevice->Refuse = 0;
    HOST_CHECK(LbpConfigurePci(Device, &Assigned.List, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Config->u.type1.MemoryBase == 0x8200 && Config->u.type1.MemoryLimit == 0x8210);
    HOST_CHECK(Config->u.type1.PrefetchBase == 0x0C01 && Config->u.type1.PrefetchLimit == 0x0FF1);
    HOST_CHECK(Config->u.type1.PrefetchBaseUpper32 == 0x3800 && Config->u.type1.PrefetchLimitUpper32 == 0x3800);
    HOST_CHECK(Config->u.type1.IOBase == 0x50 && Config->u.type1.IOLimit == 0x50);
    HOST_CHECK(Config->Command == (DECODES | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT));
    HOST_CHECK(Device->Resources->List->PartialResourceList.Count == 3);
    Writes = 0;
    HOST_CHECK(LbpConfigurePci(Device, &Assigned.List, NULL) == STATUS_SUCCESS && Writes == 0);
    StopBus();
}

static VOID
TestRefusal(VOID)
{
    static const PLACE Both[] = {{0, CmResourceTypeMemory, 0x84000000, 0x1000}, {2, CmResourceTypeMemory, 0x380000000000, 0x4000000}};
    FUNCTION *Function;
    PBUS_DEVICE Device;

    StartBus();
    Function = Plug(1, 0, ID(1));
    Range(Function, 0, 0x82000000, 0x1000, PCI_TYPE_32BIT);
    Range(Function, 2, 0, 0x4000000, WIDE);
    Plug(2, 0, ID(2));
    Discover();
    Device = Child(1, 0, FALSE);
    Function->Refuse = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses[3]);
    HOST_CHECK(Start(Device, Both, 2) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(Function->Config.u.type0.BaseAddresses[0] == 0x82000000);
    HOST_CHECK(Device->Ranges[0].Start == 0x82000000 && Device->Ranges[1].Start == 0);
    HOST_CHECK(!(Function->Config.Command & DECODES));
    HOST_CHECK(Start(Child(2, 0, FALSE), NULL, 0) == STATUS_SUCCESS);
    Function->Refuse = 0;
    HOST_CHECK(Start(Device, Both, 2) == STATUS_SUCCESS);
    Function->Config.u.type0.BaseAddresses[3] = 0;
    HOST_CHECK(Start(Device, Both, 2) == STATUS_SUCCESS);
    HOST_CHECK(Function->Config.u.type0.BaseAddresses[3] == 0x3800);
    StopBus();
}

static VOID
TestLimits(VOID)
{
    PIO_RESOURCE_REQUIREMENTS_LIST List;
    ULONG_PTR Information;
    FUNCTION *Function;
    ULONG At = 0;

    StartBus();
    Function = Plug(1, 0, ID(1));
    Range(Function, 0, 0, 0x1000, PCI_TYPE_20BIT);
    Function->Masks[0] &= 0xFFFFF;
    Range(Function, 1, 0, 0x100, PCI_ADDRESS_IO_SPACE);
    Function->Masks[1] &= MAXUSHORT;
    Discover();
    HOST_CHECK(LbpQueryResources(Child(1, 0, FALSE), TRUE, &Information) == STATUS_SUCCESS && Information);
    List = (PVOID)Information;
    Next(List, &At, IO_RESOURCE_PREFERRED, CmResourceTypeMemory, MEMORY, 0x1000, 0x1000, 0, 0xFFFFF);
    HOST_CHECK(Private(List, &At) == 0);
    Next(List, &At, IO_RESOURCE_PREFERRED, CmResourceTypePort, PORT, 0x100, 0x100, 0, MAXUSHORT);
    free(List);
    StopBus();

    StartBus();
    Function = Plug(1, 0, ID(1));
    Range(Function, 0, 0x82000000, 0x1000, PCI_TYPE_32BIT);
    Function->Config.Command = DECODES;
    Function->Refuse = FIELD_OFFSET(PCI_COMMON_CONFIG, Command);
    Plug(2, 0, ID(2));
    Discover();
    HOST_CHECK(Child(1, 0, FALSE) && Child(1, 0, FALSE)->RangeCount == 1 && Child(2, 0, FALSE));
    HOST_CHECK(Function->Config.Command == DECODES && Function->Config.u.type0.BaseAddresses[0] == 0x82000000);
    StopBus();
}

static VOID
TestCommand(VOID)
{
    const PLACE Home = {0, CmResourceTypeMemory, 0x81000000, 0x1000};
    const PLACE Move = {0, CmResourceTypeMemory, 0x82000000, 0x1000};
    FUNCTION *Function;
    PBUS_DEVICE Device;

    StartBus();
    Function = Plug(1, 0, ID(1));
    Range(Function, 0, Home.Start, Home.Length, PCI_TYPE_32BIT);
    Function->Config.Command = Function->Fixed.Command = DECODES | PCI_ENABLE_BUS_MASTER;
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(Device && Device->RangeCount == 1 && Device->Ranges[0].Length == Home.Length);
    HOST_CHECK(Device && Start(Device, &Home, 1) == STATUS_SUCCESS);
    HOST_CHECK(Device && Start(Device, &Move, 1) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(Function->Config.u.type0.BaseAddresses[0] == Home.Start && Function->Config.Command == (DECODES | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT));
    StopBus();

    StartBus();
    Function = Plug(1, 0, ID(1));
    Range(Function, 0, Home.Start, Home.Length, PCI_TYPE_32BIT);
    Function->Fixed.Command = PCI_ENABLE_BUS_MASTER;
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(Device && Start(Device, &Home, 1) == STATUS_SUCCESS);
    HOST_CHECK(Function->Config.Command == (PCI_ENABLE_MEMORY_SPACE | PCI_DISABLE_LEVEL_INTERRUPT));
    Function->Config.Command = 0;
    Function->Fixed.Command |= PCI_ENABLE_MEMORY_SPACE;
    HOST_CHECK(Device && Start(Device, &Home, 1) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(!(Function->Config.Command & (DECODES | PCI_ENABLE_BUS_MASTER)));
    Function->Config.Command = DECODES;
    Function->Fixed.Command = PCI_ENABLE_IO_SPACE;
    HOST_CHECK(Device && Start(Device, &Move, 1) == STATUS_SUCCESS);
    HOST_CHECK(Function->Config.u.type0.BaseAddresses[0] == Move.Start);
    HOST_CHECK((Function->Config.Command & DECODES) == DECODES);
    StopBus();
}

static VOID
TestRestore(VOID)
{
    FUNCTION *Function;

    StartBus();
    Function = Plug(1, 0, ID(1));
    Range(Function, 0, 0x81000000, 0x1000, PCI_TYPE_32BIT);
    Function->Config.Command = PCI_ENABLE_MEMORY_SPACE;
    Function->LoseRestore = TRUE;
    Discover();
    HOST_CHECK(Child(1, 0, FALSE) && Child(1, 0, FALSE)->RangeCount == 1 && Child(1, 0, FALSE)->Ranges[0].Length == 0x1000);
    HOST_CHECK(Function->Config.u.type0.BaseAddresses[0] == 0x81000000);
    HOST_CHECK(Function->Config.Command == PCI_ENABLE_MEMORY_SPACE);
    StopBus();
}

static VOID
TestPortOffer(ULONG Home, BOOLEAN Open)
{
    const PLACE Places[] = {{0, CmResourceTypeMemory, 0x81000000, 0x1000}, {1, CmResourceTypeNull, 0, 0}};
    PIO_RESOURCE_REQUIREMENTS_LIST Requests;
    ULONG_PTR Information = 0;
    FUNCTION *Function;
    PBUS_DEVICE Device;

    StartBus();
    Bridge.PciConfig.HeaderType = PCI_BRIDGE_TYPE;
    Bridge.PciConfig.u.type1.SecondaryBus = Bridge.PciConfig.u.type1.SubordinateBus = BUS;
    Bridge.PciConfig.Command = PCI_ENABLE_MEMORY_SPACE | (Open ? PCI_ENABLE_IO_SPACE : 0);
    Bridge.PciConfig.u.type1.IOBase = Open ? 0x40 : 0xF0;
    Bridge.PciConfig.u.type1.IOLimit = Open ? 0x40 : 0;
    Bridge.PciConfig.u.type1.MemoryBase = Bridge.PciConfig.u.type1.MemoryLimit = 0x8100;
    Function = Plug(1, 0, ID(1));
    Function->Config.Command = DECODES;
    Range(Function, 0, 0x81000000, 0x1000, PCI_TYPE_32BIT);
    Range(Function, 1, Home, 0x100, PCI_ADDRESS_IO_SPACE);
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(Device && LbpQueryResources(Device, TRUE, &Information) == STATUS_SUCCESS && Information);
    Requests = (PVOID)Information;
    if (Requests)
    {
        ULONG At = 3;

        if (Home)
            Next(Requests, &At, IO_RESOURCE_PREFERRED, CmResourceTypePort, PORT, 0x100, 1, Home, Home + 0xFF);
        Next(Requests, &At, Home ? IO_RESOURCE_ALTERNATIVE : IO_RESOURCE_PREFERRED, CmResourceTypePort, PORT, 0x100, 0x100, 0, MAXULONG);
        HOST_CHECK(Private(Requests, &At) == 1 && At == Requests->List->Count);
        free(Requests);
    }
    if (!Open)
    {
        HOST_CHECK(Device && Start(Device, Places, RTL_NUMBER_OF(Places)) == STATUS_SUCCESS);
        HOST_CHECK(Function->Config.Command == (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT));
    }
    HOST_CHECK(Function->Config.u.type0.BaseAddresses[1] == (Home | PCI_ADDRESS_IO_SPACE));
    StopBus();
}

static VOID
TestClosedPortFailure(ULONG Fail)
{
    BUS_DEVICE Root = {0};

    StartBus();
    Bridge.Parent = &Root;
    Bridge.PciConfig.HeaderType = PCI_BRIDGE_TYPE;
    Bridge.PciConfig.Command = DECODES | PCI_ENABLE_BUS_MASTER;
    Bridge.PciConfig.u.type1.IOBase = 0xF0;
    ParentPort.Present = TRUE;
    ParentPort.Config = Bridge.PciConfig;
    FailProbeWrite = Fail;
    Root.Lock.OwnerThread = KeGetCurrentThread();
    HOST_CHECK(LbpProbeWindows(&Bridge, TRUE) == STATUS_DEVICE_CONFIGURATION_ERROR);
    Root.Lock.OwnerThread = NULL;
    HOST_CHECK(!Bridge.FixedPortWindow && !Bridge.EmptyPortWindow);
    HOST_CHECK(ParentPort.WindowWrites == 2);
    if (Fail == 1)
        HOST_CHECK(!memcmp(&ParentPort.Config, &Bridge.PciConfig, sizeof(Bridge.PciConfig)));
    else
        HOST_CHECK(!(ParentPort.Config.Command & DECODES));
    FailProbeWrite = 0;
    StopBus();
}

static VOID
TestClosedPortPlug(BOOLEAN Mixed, BOOLEAN Writable, BOOLEAN Command, BOOLEAN MemoryOnly)
{
    PCM_PARTIAL_RESOURCE_LIST Windows;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests;
    ULONG_PTR Information = 0;
    PCI_COMMON_CONFIG Before;
    FUNCTION *Function;
    PBUS_DEVICE Device;
    ULONG At = 0;
    BUS_DEVICE Root = {0};

    StartBus();
    Root.BusNumber = Bridge.BusNumber;
    Root.LastBus = BUS;
    InitializeListHead(&Root.Children);
    InsertTailList(&Root.Children, &Bridge.Link);
    Bridge.Self = &BusObject;
    Bridge.Parent = &Root;
    Bridge.PciConfig.HeaderType = PCI_BRIDGE_TYPE;
    Bridge.PciConfig.u.type1.SecondaryBus = Bridge.PciConfig.u.type1.SubordinateBus = BUS;
    Bridge.PciConfig.Command = PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT;
    if (Command)
        Bridge.PciConfig.Command |= PCI_ENABLE_IO_SPACE;
    Bridge.PciConfig.u.type1.IOBase = 0xF0;
    Bridge.PciConfig.u.type1.MemoryBase = Bridge.PciConfig.u.type1.MemoryLimit = 0x8100;
    ParentPort.Present = TRUE;
    ParentPort.Config = Before = Bridge.PciConfig;
    ParentPort.Fixed.u.type1.IOBase = ParentPort.Fixed.u.type1.IOLimit = Writable ? 0x0F : MAXUCHAR;
    ParentPort.Fixed.Command = Command ? 0 : PCI_ENABLE_IO_SPACE;
    Root.Lock.OwnerThread = KeGetCurrentThread();
    HOST_CHECK(LbpPciResources(&Bridge) == STATUS_SUCCESS);
    LbpPrepareBridges(&Root, &Root.Children);
    HOST_CHECK(Bridge.BridgeStatus == STATUS_SUCCESS);
    Root.Lock.OwnerThread = NULL;
    HOST_CHECK(!memcmp(&ParentPort.Config, &Before, sizeof(Before)));
    if (!Bridge.Resources)
        return;
    Bridge.Started = TRUE;
    Windows = &Bridge.Resources->List->PartialResourceList;
    HOST_CHECK(Windows->Count == 1);
    Discover();
    HOST_CHECK(!Relations() && !Invalidations);
    Bridge.Lock.OwnerThread = KeGetCurrentThread();
    HOST_CHECK(LbpQueryResources(&Bridge, TRUE, &Information) == STATUS_SUCCESS && Information);
    Bridge.Lock.OwnerThread = NULL;
    Requests = (PVOID)Information;
    if (Requests)
    {
        ULONG Ports = 0;

        for (ULONG I = 0; I < Requests->List->Count; ++I)
        {
            PIO_RESOURCE_DESCRIPTOR Request = Requests->List->Descriptors + I;

            if (Request->Type != CmResourceTypePort)
                continue;
            ++Ports;
            HOST_CHECK(Request->Flags & CM_RESOURCE_PORT_WINDOW_DECODE);
            HOST_CHECK(!Request->u.Port.Length && Request->u.Port.Alignment == 0x1000);
            HOST_CHECK(I + 1 < Requests->List->Count && Request[1].Type == CmResourceTypeDevicePrivate && Request[1].u.DevicePrivate.Data[1] == 9);
        }
        HOST_CHECK(Ports == Writable);
        free(Requests);
        Information = 0;
    }
    Function = Plug(0, 0, ID(1));
    if (MemoryOnly)
    {
        Range(Function, 0, 0, 0x1000, PCI_TYPE_32BIT);
        HOST_CHECK(Relations() == 1 && Invalidations == !Writable);
        HOST_CHECK(Relations() == 1 && Invalidations == !Writable);
        StopBus();
        free(Bridge.Resources);
        return;
    }
    Range(Function, 0, 0, 8, PCI_ADDRESS_IO_SPACE);
    if (Mixed)
        Range(Function, 1, 0, 0x1000, PCI_TYPE_32BIT);
    HOST_CHECK(Relations() == 1);
    Device = Child(0, 0, FALSE);
    HOST_CHECK(Device != NULL);
    if (!Device)
    {
        StopBus();
        free(Bridge.Resources);
        return;
    }
    Bridge.Lock.OwnerThread = Device->Lock.OwnerThread = KeGetCurrentThread();
    HOST_CHECK(LbpQueryResources(Device, TRUE, &Information) == STATUS_SUCCESS && Information);
    Device->Lock.OwnerThread = Bridge.Lock.OwnerThread = NULL;
    Requests = (PVOID)Information;
    if (Requests)
    {
        if (Mixed)
        {
            PIO_RESOURCE_DESCRIPTOR Empty = Take(Requests, &At);

            HOST_CHECK(Empty->Type == CmResourceTypeNull && !Empty->Flags && !Empty->Option && !Empty->ShareDisposition);
            Next(Requests, &At, IO_RESOURCE_PREFERRED, CmResourceTypeMemory, CM_RESOURCE_MEMORY_BAR, 0x1000, 0x1000, 0, MAXULONG);
            HOST_CHECK(Private(Requests, &At) == 1);
        }
        else
        {
            Next(Requests, &At, IO_RESOURCE_PREFERRED, CmResourceTypePort, PORT, 8, 8, 0, MAXULONG);
            HOST_CHECK(Private(Requests, &At) == 0);
        }
        HOST_CHECK(At == Requests->List->Count);
        free(Requests);
    }
    if (Mixed)
    {
        PCM_RESOURCE_LIST Assigned = LbpResources(3, PCIBus, BUS);
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Item;

        if (!Assigned)
        {
            HOST_CHECK_MSG(FALSE, "no space for the assigned ranges");
            StopBus();
            free(Bridge.Resources);
            return;
        }
        Item = Assigned->List->PartialResourceList.PartialDescriptors;
        Assigned->List->PartialResourceList.Count = 3;
        HOST_CHECK(NT_SUCCESS(RtlCmEncodeMemIoResource(Item + 1, CmResourceTypeMemory, 0x1000, 0x81000000)));
        Item[2].Type = CmResourceTypeDevicePrivate;
        Item[2].u.DevicePrivate.Data[0] = LBP_PRIVATE_RANGE;
        Item[2].u.DevicePrivate.Data[1] = 1;
        HOST_CHECK(LbpConfigurePci(Device, Assigned, NULL) == STATUS_SUCCESS);
        free(Assigned);
        HOST_CHECK(Function->Config.Command == (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT));
        HOST_CHECK(Function->Config.u.type0.BaseAddresses[1] == 0x81000000);
    }
    HOST_CHECK(Relations() == 1 && Child(0, 0, FALSE) == Device);
    HOST_CHECK(Function->Config.u.type0.BaseAddresses[0] == PCI_ADDRESS_IO_SPACE);
    HOST_CHECK(!(Function->Config.Command & PCI_ENABLE_IO_SPACE));
    HOST_CHECK(Bridge.Started && !memcmp(&Bridge.PciConfig, &Before, sizeof(Before)));
    HOST_CHECK(!memcmp(&ParentPort.Config, &Before, sizeof(Before)));
    HOST_CHECK(Invalidations == !Writable);
    Bridge.PciConfig.Command |= PCI_ENABLE_IO_SPACE;
    Bridge.PciConfig.u.type1.IOBase = Bridge.PciConfig.u.type1.IOLimit = 0x40;
    Windows->Count = 0;
    LbpAddWindows(&Bridge, Windows);
    HOST_CHECK(Windows->Count == 2);
    Bridge.Lock.OwnerThread = Device->Lock.OwnerThread = KeGetCurrentThread();
    Information = 0;
    HOST_CHECK(LbpQueryResources(Device, TRUE, &Information) == STATUS_SUCCESS && Information);
    Device->Lock.OwnerThread = Bridge.Lock.OwnerThread = NULL;
    Requests = (PVOID)Information;
    At = 0;
    Next(Requests, &At, IO_RESOURCE_PREFERRED, CmResourceTypePort, PORT, 8, 8, 0, MAXULONG);
    HOST_CHECK(Private(Requests, &At) == 0);
    free(Requests);
    StopBus();
    free(Bridge.Resources);
}

static VOID
TestPrimary(VOID)
{
    FUNCTION *Outer;
    PBUS_DEVICE Device;

    StartBus();
    Bus.LastBus = BUS + 2;
    Outer = Port(1, BUS + 1, BUS + 2);
    Outer->Fixed.u.type1.PrimaryBus = MAXUCHAR;
    Outer->Config.u.type1.PrimaryBus = 0;
    Behind = Plug(0, 1, ID(21));
    Behind->Config.HeaderType = PCI_BRIDGE_TYPE;
    Behind->Config.u.type1.SecondaryBus = Behind->Config.u.type1.SubordinateBus = BUS + 2;
    Behind->Fixed.u.type1.PrimaryBus = MAXUCHAR;
    Deeper = Plug(0, 2, ID(22));
    Range(Deeper, 0, 0, 0x200000, PCI_TYPE_32BIT);
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(Device && !Outer->BusWrites && !Behind->BusWrites);
    HOST_CHECK(Outer->Config.u.type1.SecondaryBus == BUS + 1 && Outer->Config.u.type1.SubordinateBus == BUS + 2);
    HOST_CHECK(Device && Device->WindowCount == 1 && Device->Windows[WindowMemory].Length == 0x200000);
    StopBus();

    StartBus();
    Bus.LastBus = BUS + 1;
    Outer = Port(1, 0, 0);
    Outer->Config.u.type1.PrimaryBus = 0;
    Outer->Fixed.u.type1.PrimaryBus = MAXUCHAR;
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(Device && LbpConfigurePci(Device, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Device && !Device->PciConfig.u.type1.PrimaryBus && !Outer->Config.u.type1.PrimaryBus);
    HOST_CHECK(Outer->Config.u.type1.SecondaryBus == BUS + 1 && Outer->Config.u.type1.SubordinateBus == BUS + 1);
    StopBus();

    StartBus();
    Bus.LastBus = BUS + 1;
    Outer = Port(1, 0, 0);
    Outer->Config.Command = Outer->Fixed.Command = PCI_ENABLE_BUS_MASTER;
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(Device && LbpConfigurePci(Device, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Outer->Config.u.type1.SecondaryBus == BUS + 1 && Outer->Config.Command == (PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT));
    StopBus();
}

static VOID
TestSingleWindowClose(BOOLEAN Io)
{
    union { CM_RESOURCE_LIST List; UCHAR Room[sizeof(CM_RESOURCE_LIST) + sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)]; } Assigned = {0};
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = Assigned.List.List->PartialResourceList.PartialDescriptors;
    PPCI_COMMON_CONFIG Config;
    PBUS_DEVICE Device;

    StartBus();
    Bus.LastBus = BUS + 1;
    Config = &Port(1, BUS + 1, BUS + 1)->Config;
    Config->Command = DECODES | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT;
    if (Io)
        Config->u.type1.IOBase = Config->u.type1.IOLimit = 0x60;
    else
    {
        Config->u.type1.IOBase = 0;
        Config->u.type1.PrefetchBase = Config->u.type1.PrefetchLimit = 0x8201;
    }
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(Device && Device->Resources->List->PartialResourceList.Count == 1);
    if (Device)
    {
        Device->Started = TRUE;
        Device->Lock.OwnerThread = KeGetCurrentThread();
        Assigned.List.Count = 1;
        Assigned.List.List->PartialResourceList.Count = 2;
        Item->Flags = Io ? CM_RESOURCE_PORT_WINDOW_DECODE | CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_POSITIVE_DECODE :
                      CM_RESOURCE_MEMORY_WINDOW_DECODE | CM_RESOURCE_MEMORY_PREFETCHABLE;
        Item[1].Type = CmResourceTypeDevicePrivate;
        Item[1].u.DevicePrivate.Data[0] = 1;
        Item[1].u.DevicePrivate.Data[1] = Io ? 9 : 8;
        HOST_CHECK(LbpConfigurePci(Device, &Assigned.List, NULL) == STATUS_SUCCESS);
        HOST_CHECK((Config->Command & DECODES) == (Io ? PCI_ENABLE_MEMORY_SPACE : PCI_ENABLE_IO_SPACE));
        HOST_CHECK(!Device->Resources->List->PartialResourceList.Count);
        Device->Lock.OwnerThread = NULL;
    }
    StopBus();
}

static VOID
TestWindowRebalance(VOID)
{
    union { CM_RESOURCE_LIST List; UCHAR Room[sizeof(CM_RESOURCE_LIST) + 5 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)]; } Assigned = {0};
    PCM_PARTIAL_RESOURCE_LIST List = &Assigned.List.List->PartialResourceList;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = List->PartialDescriptors;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests;
    ULONG_PTR Information = 0;
    PBUS_DEVICE Device;
    FUNCTION *Outer;
    PPCI_COMMON_CONFIG Config;

    StartBus();
    Bus.LastBus = BUS + 1;
    Outer = Port(1, BUS + 1, BUS + 1);
    Config = &Outer->Config;
    Config->Command = DECODES | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT;
    Config->u.type1.MemoryBase = 0x8160;
    Config->u.type1.MemoryLimit = 0x8170;
    Config->u.type1.PrefetchBase = 1;
    Config->u.type1.PrefetchLimit = 0xfff1;
    Config->u.type1.PrefetchBaseUpper32 = 0x3800;
    Config->u.type1.PrefetchLimitUpper32 = 0x3807;
    Config->u.type1.IOBase = Config->u.type1.IOLimit = 0x60;
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(Device && Device->Resources->List->PartialResourceList.Count == 3);
    if (!Device)
    {
        StopBus();
        return;
    }
    Device->Started = TRUE;
    Device->Lock.OwnerThread = KeGetCurrentThread();
    Assigned.List.Count = 1;
    List->Count = 6;
    for (ULONG I = 0; I < 3; ++I)
    {
        Item[I * 2 + 1].Type = CmResourceTypeDevicePrivate;
        Item[I * 2 + 1].u.DevicePrivate.Data[0] = 1;
        Item[I * 2 + 1].u.DevicePrivate.Data[1] = 7 + I;
    }
    Item[0].Flags = CM_RESOURCE_MEMORY_WINDOW_DECODE;
    HOST_CHECK(NT_SUCCESS(RtlCmEncodeMemIoResource(Item, CmResourceTypeMemory, 0x200000, 0x82000000)));
    Item[2].Flags = CM_RESOURCE_MEMORY_WINDOW_DECODE | CM_RESOURCE_MEMORY_PREFETCHABLE;
    Item[4].Flags = CM_RESOURCE_PORT_WINDOW_DECODE | CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_POSITIVE_DECODE;
    HOST_CHECK(NT_SUCCESS(RtlCmEncodeMemIoResource(Item + 4, CmResourceTypePort, 0x1000, 0x6000)));
    Outer->Refuse = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.MemoryBase);
    HOST_CHECK(LbpConfigurePci(Device, &Assigned.List, NULL) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(Config->u.type1.MemoryBase == 0x8160 && Config->u.type1.PrefetchBaseUpper32 == 0x3800);
    HOST_CHECK(Device->Resources->List->PartialResourceList.Count == 3);
    Outer->Refuse = 0;
    HOST_CHECK(LbpConfigurePci(Device, &Assigned.List, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Config->u.type1.MemoryBase == 0x8200 && Config->u.type1.MemoryLimit == 0x8210);
    HOST_CHECK(Config->u.type1.PrefetchBase == 0xfff1 && Config->u.type1.PrefetchLimit == 1);
    HOST_CHECK(!Config->u.type1.PrefetchBaseUpper32 && !Config->u.type1.PrefetchLimitUpper32);
    HOST_CHECK((Config->Command & DECODES) == DECODES && Config->u.type1.IOBase == 0x60);
    HOST_CHECK(Device->Resources->List->PartialResourceList.Count == 2);
    Device->RestartEmpty = TRUE;
    HOST_CHECK(LbpQueryResources(Device, TRUE, &Information) == STATUS_SUCCESS && Information);
    Requests = (PVOID)Information;
    if (Requests)
    {
        PIO_RESOURCE_LIST Next = Requests->List;

        HOST_CHECK(Next->Count == 6);
        if (Next->Count == 6)
        {
            HOST_CHECK(Next->Descriptors[2].Type == CmResourceTypeMemory && Next->Descriptors[2].Flags == Item[2].Flags);
            HOST_CHECK(!Next->Descriptors[2].u.Memory.Length && Next->Descriptors[2].u.Memory.Alignment == 0x100000);
            HOST_CHECK(Next->Descriptors[3].Type == CmResourceTypeDevicePrivate && Next->Descriptors[3].u.DevicePrivate.Data[1] == 8);
        }
        free(Requests);
    }
    Device->RestartEmpty = FALSE;
    Writes = 0;
    HOST_CHECK(LbpConfigurePci(Device, &Assigned.List, NULL) == STATUS_SUCCESS && !Writes);
    Item[4].Type = CmResourceTypeNull;
    RtlZeroMemory(&Item[4].u, sizeof(Item[4].u));
    HOST_CHECK(LbpConfigurePci(Device, &Assigned.List, NULL) == STATUS_SUCCESS);
    HOST_CHECK((Config->Command & DECODES) == PCI_ENABLE_MEMORY_SPACE);
    HOST_CHECK(Config->u.type1.MemoryBase == 0x8200 && Config->u.type1.IOBase == 0xf0 && !Config->u.type1.IOLimit);
    HOST_CHECK(Device->Resources->List->PartialResourceList.Count == 1);
    Config->Command |= PCI_ENABLE_IO_SPACE;
    List->Count = 4;
    HOST_CHECK(LbpConfigurePci(Device, &Assigned.List, NULL) == STATUS_SUCCESS);
    HOST_CHECK((Config->Command & DECODES) == DECODES);
    Device->Lock.OwnerThread = NULL;
    StopBus();
}

static VOID
TestOptionalWindows(BOOLEAN Ports, BOOLEAN Prefetch)
{
    CM_RESOURCE_LIST Assigned = {0};
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = Assigned.List->PartialResourceList.PartialDescriptors;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests;
    ULONG_PTR Information = 0;
    PBUS_DEVICE Device;
    FUNCTION *Outer;
    PPCI_COMMON_CONFIG Config;

    StartBus();
    Bus.LastBus = BUS + 1;
    Outer = Port(1, BUS + 1, BUS + 1);
    Config = &Outer->Config;
    Config->Command = PCI_ENABLE_MEMORY_SPACE;
    Config->u.type1.IOBase = 0;
    Config->u.type1.PrefetchBase = Config->u.type1.PrefetchLimit = 0;
    if (!Ports)
        Outer->Fixed.u.type1.IOBase = Outer->Fixed.u.type1.IOLimit = MAXUCHAR;
    if (!Prefetch)
        Outer->Fixed.u.type1.PrefetchBase = Outer->Fixed.u.type1.PrefetchLimit = MAXUSHORT;
    Behind = Plug(0, 1, ID(21));
    Range(Behind, 0, 0, 0x200000, WIDE);
    Range(Behind, 2, 0, 0x100, PCI_ADDRESS_IO_SPACE);
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(Outer->WindowWrites && !Config->u.type1.IOBase && !Config->u.type1.PrefetchBase);
    HOST_CHECK(Config->Command == PCI_ENABLE_MEMORY_SPACE);
    HOST_CHECK(Device && LbpQueryResources(Device, TRUE, &Information) == STATUS_SUCCESS && Information);
    Requests = (PVOID)Information;
    if (Requests)
    {
        PIO_RESOURCE_DESCRIPTOR Request = Requests->List->Descriptors;

        HOST_CHECK(Requests->List->Count == (Ports ? 5 : 2));
        HOST_CHECK(Request->Type == CmResourceTypeMemory && Request->u.Memory.Length == 0x200000);
        HOST_CHECK(Request->u.Memory.MaximumAddress.QuadPart == MAXULONG);
        HOST_CHECK(!!(Request->Flags & CM_RESOURCE_MEMORY_PREFETCHABLE) == Prefetch);
        HOST_CHECK(Request[1].Type == CmResourceTypeDevicePrivate && Request[1].u.DevicePrivate.Data[1] == (Prefetch ? 8 : 7));
        if (Ports && Requests->List->Count >= 5)
        {
            HOST_CHECK(Request[2].Type == CmResourceTypePort && (Request[2].Flags & CM_RESOURCE_PORT_WINDOW_DECODE));
            HOST_CHECK(Request[3].Type == CmResourceTypeNull && Request[3].Option == IO_RESOURCE_ALTERNATIVE);
            HOST_CHECK(Request[4].Type == CmResourceTypeDevicePrivate && Request[4].u.DevicePrivate.Data[1] == 9);
        }
        free(Requests);
    }
    Assigned.Count = 1;
    Assigned.List->PartialResourceList.Count = 1;
    Item->Flags = CM_RESOURCE_MEMORY_WINDOW_DECODE | (Prefetch ? CM_RESOURCE_MEMORY_PREFETCHABLE : 0);
    HOST_CHECK(NT_SUCCESS(RtlCmEncodeMemIoResource(Item, CmResourceTypeMemory, 0x200000, 0x81000000)));
    HOST_CHECK(Device && LbpConfigurePci(Device, &Assigned, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Config->Command == (PCI_ENABLE_BUS_MASTER | PCI_ENABLE_MEMORY_SPACE | PCI_DISABLE_LEVEL_INTERRUPT));
    HOST_CHECK((Prefetch ? Config->u.type1.PrefetchBase : Config->u.type1.MemoryBase) == 0x8100);
    HOST_CHECK(Prefetch || !Config->u.type1.PrefetchBase);
    HOST_CHECK(!Config->u.type1.IOBase && !Config->u.type1.IOLimit);
    HOST_CHECK(Device && Device->Resources->List->PartialResourceList.Count == 1);
    StopBus();
}

static VOID
TestClosed(VOID)
{
    ULONG_PTR Information = 0;
    FUNCTION *PortDevice;
    PBUS_DEVICE Device;

    StartBus();
    Bus.LastBus = BUS + 1;
    PortDevice = Port(1, BUS + 1, BUS + 1);
    Range(PortDevice, 0, 0x81000000, 0x1000, PCI_TYPE_32BIT);
    PortDevice->Config.Command = PCI_ENABLE_MEMORY_SPACE;
    Behind = Plug(0, 1, ID(21));
    Range(Behind, 0, 0, 0x1000, PCI_TYPE_32BIT);
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(Device && LbpQueryResources(Device, TRUE, &Information) == STATUS_SUCCESS && Information);
    if (Information)
    {
        PIO_RESOURCE_LIST Requests = ((PIO_RESOURCE_REQUIREMENTS_LIST)Information)->List;

        HOST_CHECK(Requests->Count == 5);
        HOST_CHECK(Requests->Count >= 5 && Requests->Descriptors[3].u.Memory.Length == 0x100000);
        HOST_CHECK(Requests->Count >= 5 && Requests->Descriptors[4].u.DevicePrivate.Data[1] == 7);
        free((PVOID)Information);
    }
    HOST_CHECK(PortDevice->Config.u.type1.SecondaryBus == BUS + 1);
    HOST_CHECK(PortDevice->Config.u.type1.BaseAddresses[0] == 0x81000000);
    HOST_CHECK(PortDevice->Config.Command == PCI_ENABLE_MEMORY_SPACE);
    StopBus();

    StartBus();
    Bus.LastBus = BUS + 1;
    PortDevice = Port(1, BUS + 1, BUS + 1);
    PortDevice->Config.Command = PCI_ENABLE_MEMORY_SPACE;
    PortDevice->Config.u.type1.MemoryBase = 0x8400;
    PortDevice->Config.u.type1.MemoryLimit = 0x84F0;
    Port(2, BUS + 1, BUS + 1)->Config.Command = DECODES;
    Discover();
    HOST_CHECK(LbpConfigurePci(Child(2, 0, FALSE), NULL, NULL) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(Functions[2][0].Config.u.type1.SecondaryBus == 0);
    HOST_CHECK(!(Functions[2][0].Config.Command & DECODES));
    HOST_CHECK(PortDevice->Config.u.type1.MemoryBase == 0x8400 && PortDevice->Config.u.type1.MemoryLimit == 0x84F0);
    HOST_CHECK(PortDevice->Config.u.type1.SecondaryBus == BUS + 1 && PortDevice->Config.Command == PCI_ENABLE_MEMORY_SPACE);
    StopBus();
}

static VOID
TestDormantWindows(VOID)
{
    CM_RESOURCE_LIST Assigned = {0};
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = Assigned.List->PartialResourceList.PartialDescriptors;
    PPCI_COMMON_CONFIG Config;
    PBUS_DEVICE Device;
    ULONG_PTR Information = 0;

    StartBus();
    Bus.LastBus = BUS + 1;
    Config = &Port(1, 0, 0)->Config;
    Config->u.type1.PrefetchBase = 0x9001;
    Config->u.type1.PrefetchLimit = 0x90F1;
    Behind = Plug(0, 1, ID(21));
    Range(Behind, 0, 0, 0x1000, PCI_TYPE_32BIT);
    Discover();
    Device = Child(1, 0, FALSE);
    Assigned.Count = 1;
    Assigned.List->PartialResourceList.Count = 1;
    Item->Flags = CM_RESOURCE_MEMORY_WINDOW_DECODE;
    HOST_CHECK(NT_SUCCESS(RtlCmEncodeMemIoResource(Item, CmResourceTypeMemory, 0x100000, 0x81000000)));
    HOST_CHECK(LbpConfigurePci(Device, &Assigned, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Config->u.type1.PrefetchBase > Config->u.type1.PrefetchLimit);
    HOST_CHECK(Device->Resources->List->PartialResourceList.Count == 1);
    StopBus();

    StartBus();
    Bus.LastBus = BUS + 1;
    Config = &Port(1, 0, 0)->Config;
    Config->Command = PCI_ENABLE_MEMORY_SPACE;
    Config->u.type1.MemoryBase = 0x8400;
    Config->u.type1.MemoryLimit = 0x84F0;
    Behind = Plug(0, 1, ID(21));
    Range(Behind, 0, 0, 0x1000, PCI_TYPE_32BIT);
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(Device && LbpQueryResources(Device, TRUE, &Information) == STATUS_SUCCESS && Information);
    if (Information)
    {
        PIO_RESOURCE_LIST Requests = ((PIO_RESOURCE_REQUIREMENTS_LIST)Information)->List;

        HOST_CHECK(Requests->Count == 3);
        HOST_CHECK(Requests->Descriptors[0].u.Memory.MinimumAddress.QuadPart == 0x84000000);
        HOST_CHECK(Requests->Count == 3 && Requests->Descriptors[1].Option == IO_RESOURCE_ALTERNATIVE);
        HOST_CHECK(Requests->Count == 3 && Requests->Descriptors[2].Type == CmResourceTypeDevicePrivate && Requests->Descriptors[2].u.DevicePrivate.Data[1] == 7);
        free((PVOID)Information);
    }
    StopBus();
}

static VOID
TestNested(VOID)
{
    PPCI_COMMON_CONFIG Outer;
    PIO_RESOURCE_REQUIREMENTS_LIST List;
    ULONG_PTR Information = 0;
    PBUS_DEVICE Device;

    StartBus();
    Bus.LastBus = BUS + 2;
    Outer = &Port(1, 0, 0)->Config;
    Behind = Plug(0, 1, ID(21));
    Behind->Config.HeaderType = PCI_BRIDGE_TYPE;
    Behind->Config.BaseClass = PCI_CLASS_BRIDGE_DEV;
    Behind->Config.SubClass = PCI_SUBCLASS_BR_PCI_TO_PCI;
    Deeper = Plug(0, 2, ID(22));
    Range(Deeper, 0, 0, 0x800000, PCI_TYPE_32BIT);
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(Outer->u.type1.SecondaryBus == BUS + 1 && Outer->u.type1.SubordinateBus == BUS + 2);
    HOST_CHECK(Behind->Config.u.type1.PrimaryBus == BUS + 1 && Behind->Config.u.type1.SecondaryBus == BUS + 2);
    HOST_CHECK(Behind->Config.u.type1.SubordinateBus == BUS + 2);
    HOST_CHECK(Device && LbpQueryResources(Device, TRUE, &Information) == STATUS_SUCCESS && Information);
    List = (PVOID)Information;
    HOST_CHECK(List && List->List->Count == 2 && List->List->Descriptors[0].u.Memory.Length == 0x800000);
    free(List);
    StopBus();

    StartBus();
    Bus.LastBus = BUS + 2;
    Port(2, 0, 0);
    Discover();
    Port(1, 0, 0);
    HOST_CHECK(Relations() == 0x10100);
    HOST_CHECK(Functions[1][0].Config.u.type1.SecondaryBus != Functions[2][0].Config.u.type1.SecondaryBus);
    StopBus();
}

/* Asks the running bridge to stop and returns what it then wants, or wants still */
static PIO_RESOURCE_REQUIREMENTS_LIST
Grow(NTSTATUS Expected)
{
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    Bus.Lock.OwnerThread = Bridge.Lock.OwnerThread = KeGetCurrentThread();
    Status = LbpGrowWindows(&Bus);
    HOST_CHECK_MSG(Status == Expected, "status %x, not %x", Status, Expected);
    HOST_CHECK(!Bridge.WindowCount == !NT_SUCCESS(Status));
    HOST_CHECK(LbpQueryResources(&Bridge, TRUE, &Information) == STATUS_SUCCESS && Information);
    Bus.Lock.OwnerThread = Bridge.Lock.OwnerThread = NULL;
    return (PVOID)Information;
}

static VOID
TestGrow(BOOLEAN Fixed)
{
    const USHORT Ports = CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_POSITIVE_DECODE | CM_RESOURCE_PORT_WINDOW_DECODE;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item;
    PIO_RESOURCE_REQUIREMENTS_LIST List;
    PCM_RESOURCE_LIST Assigned;
    PCI_COMMON_CONFIG Before;
    FUNCTION *Function;
    PBUS_DEVICE Device;
    BUS_DEVICE Root = {0};
    ULONG At;

    StartBus();
    Root.BusNumber = Bridge.BusNumber;
    Root.LastBus = BUS;
    InitializeListHead(&Root.Children);
    InsertTailList(&Root.Children, &Bridge.Link);
    Bridge.Self = &BusObject;
    Bridge.Parent = &Root;
    Bridge.PciConfig.HeaderType = PCI_BRIDGE_TYPE;
    Bridge.PciConfig.u.type1.SecondaryBus = Bridge.PciConfig.u.type1.SubordinateBus = BUS;
    Bridge.PciConfig.Command = DECODES | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT;
    Bridge.PciConfig.u.type1.IOBase = 0xF0;
    Bridge.PciConfig.u.type1.MemoryBase = Bridge.PciConfig.u.type1.MemoryLimit = 0x8100;
    Bridge.PciConfig.u.type1.PrefetchBase = 0xFFF1;
    Bridge.PciConfig.u.type1.PrefetchLimit = 1;
    ParentPort.Present = TRUE;
    ParentPort.Config = Bridge.PciConfig;
    ParentPort.Fixed.u.type1.IOBase = ParentPort.Fixed.u.type1.IOLimit = Fixed ? MAXUCHAR : 0x0F;
    Root.Lock.OwnerThread = KeGetCurrentThread();
    HOST_CHECK(LbpPciResources(&Bridge) == STATUS_SUCCESS);
    LbpPrepareBridges(&Root, &Root.Children);
    HOST_CHECK(Bridge.BridgeStatus == STATUS_SUCCESS && Bridge.FixedPortWindow == Fixed && Bridge.EmptyPortWindow == !Fixed);
    Root.Lock.OwnerThread = NULL;
    Bridge.Started = TRUE;
    Discover();
    free(Grow(STATUS_NOT_SUPPORTED));

    Function = Plug(0, 0, ID(1));
    Range(Function, 0, 0, 0x1000, PCI_TYPE_32BIT);
    HOST_CHECK(Relations() == 1);
    free(Grow(STATUS_NOT_SUPPORTED));
    Function->Present = FALSE;
    HOST_CHECK(Relations() == 0);
    Remove(Child(0, 0, TRUE));

    Function = Plug(0, 0, ID(2));
    Range(Function, 0, 0, 0x1000000, PCI_TYPE_32BIT);
    Range(Function, 1, 0, 0x20, PCI_ADDRESS_IO_SPACE);
    HOST_CHECK(Relations() == 1);
    Device = Child(0, 0, FALSE);
    Before = Bridge.PciConfig;
    Device->Started = TRUE;
    free(Grow(STATUS_DEVICE_BUSY));
    Device->Started = FALSE;
    List = Grow(STATUS_SUCCESS);
    HOST_CHECK(!memcmp(&Bridge.PciConfig, &Before, sizeof(Before)) && !memcmp(&ParentPort.Config, &Before, sizeof(Before)));
    At = 0;
    Next(List, &At, IO_RESOURCE_PREFERRED, CmResourceTypeMemory, CM_RESOURCE_MEMORY_WINDOW_DECODE, 0x1000000, 0x1000000, 0x1000000, MAXULONG);
    HOST_CHECK(Private(List, &At) == 7);
    if (!Fixed)
    {
        Next(List, &At, IO_RESOURCE_PREFERRED, CmResourceTypePort, Ports, 0x1000, 0x1000, 0x1000, MAXUSHORT);
        HOST_CHECK(Take(List, &At)->Type == CmResourceTypeNull);
        HOST_CHECK(Private(List, &At) == 9);
    }
    HOST_CHECK(At == List->List->Count);
    free(List);

    Assigned = LbpResources(4, PCIBus, 0);
    HOST_CHECK(Assigned != NULL);
    if (Assigned)
    {
        Item = Assigned->List->PartialResourceList.PartialDescriptors;
        Assigned->List->PartialResourceList.Count = Fixed ? 2 : 4;
        HOST_CHECK(NT_SUCCESS(RtlCmEncodeMemIoResource(Item, CmResourceTypeMemory, 0x1000000, 0x90000000)));
        Item[0].Flags = CM_RESOURCE_MEMORY_WINDOW_DECODE;
        Item[1].Type = Item[3].Type = CmResourceTypeDevicePrivate;
        Item[1].u.DevicePrivate.Data[0] = Item[3].u.DevicePrivate.Data[0] = LBP_PRIVATE_RANGE;
        Item[1].u.DevicePrivate.Data[1] = 7;
        Item[3].u.DevicePrivate.Data[1] = 9;
        HOST_CHECK(NT_SUCCESS(RtlCmEncodeMemIoResource(Item + 2, CmResourceTypePort, 0x1000, 0x5000)));
        Item[2].Flags = Ports;
        Bridge.Lock.OwnerThread = KeGetCurrentThread();
        Restarting = TRUE;
        HOST_CHECK(LbpConfigurePci(&Bridge, Assigned, NULL) == STATUS_SUCCESS);
        Restarting = FALSE;
        Bridge.Lock.OwnerThread = NULL;
        free(Assigned);
        HOST_CHECK(!Bridge.WindowCount && !Bridge.EmptyPortWindow && Bridge.FixedPortWindow == Fixed);
        HOST_CHECK(ParentPort.Config.u.type1.MemoryBase == 0x9000 && ParentPort.Config.u.type1.MemoryLimit == 0x90F0);
        HOST_CHECK(ParentPort.Config.u.type1.IOBase == (Fixed ? 0xF0 : 0x50) && ParentPort.Config.u.type1.IOLimit == (Fixed ? 0 : 0x50));
        HOST_CHECK((ParentPort.Config.Command & DECODES) == (Fixed ? PCI_ENABLE_MEMORY_SPACE : DECODES));
        free(Grow(STATUS_NOT_SUPPORTED));
    }
    StopBus();
    free(Bridge.Resources);
    Bridge.Resources = NULL;
}

static VOID
TestUnmeasured(VOID)
{
    FUNCTION *Function;
    PBUS_DEVICE Device;

    StartBus();
    Bus.LastBus = BUS + 2;
    Function = Port(1, BUS + 1, BUS + 1);
    Function->Config.u.type1.PrefetchBase = Function->Config.u.type1.PrefetchLimit = 0;
    Function->Config.Command = Function->Fixed.Command = DECODES | PCI_ENABLE_BUS_MASTER;
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(Device && !Device->WindowCount && LbpConfigurePci(Device, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Function->Config.u.type1.SecondaryBus == BUS + 1 && Function->Config.u.type1.SubordinateBus == BUS + 1);
    HOST_CHECK(!Function->BusWrites && !Function->WindowWrites);
    StopBus();

    StartBus();
    Bus.LastBus = BUS + 2;
    Port(1, BUS + 1, BUS + 1);
    Behind = Plug(0, 1, ID(21));
    Range(Behind, 0, 0, 0x100000000, PCI_TYPE_64BIT);
    Range(Behind, 2, 0, 0x200000, PCI_TYPE_32BIT);
    Discover();
    Device = Child(1, 0, FALSE);
    HOST_CHECK(Device && NT_SUCCESS(Device->BridgeStatus) && Device->WindowCount == 1);
    HOST_CHECK(Device && Device->Windows[0].Length == 0x200000 && !Device->Windows[1].Length && !Device->Windows[2].Length);
    StopBus();
}

int
main(void)
{
    TestPort(PciExpressRootPort);
    TestPort(PciExpressDownstreamSwitchPort);
    TestPort(PciExpressToPciXBridge);
    TestPayload(TRUE, MaxPayload128Bytes, FALSE);
    TestPayload(TRUE, MaxPayload256Bytes, FALSE);
    TestPayload(TRUE, MaxPayload1024Bytes, FALSE);
    TestPayload(FALSE, MaxPayload128Bytes, FALSE);
    TestPayload(TRUE, MaxPayload128Bytes, TRUE);
    TestPlug();
    TestSwitchPayload();
    TestSlotBounce();
    TestSilence();
    TestResume();
    TestBroken();
    TestOffer();
    TestPlace();
    TestDebugger();
    TestScreen();
    TestNumbers();
    TestBusReadback();
    TestWindows();
    TestSingleWindowClose(TRUE);
    TestSingleWindowClose(FALSE);
    TestWindowRebalance();
    TestRefusal();
    TestLimits();
    TestCommand();
    TestRestore();
    TestPortOffer(0x4000, TRUE);
    TestPortOffer(0x3000, TRUE);
    TestPortOffer(0, TRUE);
    TestPortOffer(0x4000, FALSE);
    TestPortOffer(0, FALSE);
    for (ULONG I = 0; I < 8; ++I)
        TestClosedPortPlug(!!(I & 1), !!(I & 2), !!(I & 4), FALSE);
    TestClosedPortPlug(FALSE, FALSE, TRUE, TRUE);
    TestClosedPortPlug(FALSE, TRUE, TRUE, TRUE);
    TestClosedPortFailure(1);
    TestClosedPortFailure(2);
    TestPrimary();
    TestOptionalWindows(FALSE, TRUE);
    TestOptionalWindows(TRUE, FALSE);
    TestOptionalWindows(TRUE, TRUE);
    TestClosed();
    TestDormantWindows();
    TestNested();
    TestGrow(FALSE);
    TestGrow(TRUE);
    TestUnmeasured();
    return HOST_CHECK_DONE();
}
