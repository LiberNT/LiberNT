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

#define BUS 3
#define DECODES (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_IO_SPACE)
#define WIDE (PCI_TYPE_64BIT | PCI_ADDRESS_MEMORY_PREFETCHABLE)
#define ID(Device) (0x1B360000 | (Device))

typedef struct
{
    BOOLEAN Present, Stuck, Mute;
    PCI_COMMON_CONFIG Config;
    ULONG Masks[PCI_TYPE0_ADDRESSES];
} FUNCTION;

static FUNCTION Functions[PCI_MAX_DEVICES][PCI_MAX_FUNCTION], *Returning;
static BUS_DEVICE Bus, Bridge;
static DEVICE_OBJECT BusObject;
static ULONG Writes, Deleted, Asked, References;
static BOOLEAN Awake;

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
        memcpy(Buffer, (PUCHAR)&Bridge.PciConfig + Offset, Length);
        return Length;
    }
    HOST_CHECK(Number == BUS && Offset + Length <= sizeof(Function->Config));
    if (Function->Present)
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

    HOST_CHECK(Number == BUS && Function->Present && Offset + Length <= sizeof(Function->Config));
    if (Function->Mute)
        return 0;
    ++Writes;
    if (Offset < First || Index >= PCI_TYPE0_ADDRESSES)
    {
        memcpy((PUCHAR)&Function->Config + Offset, Buffer, Length);
        return Length;
    }
    /* A range that moves while it is decoded may answer for another device */
    HOST_CHECK(Length == sizeof(ULONG) && !(Function->Config.Command & DECODES));
    Range = &Function->Config.u.type0.BaseAddresses[Index];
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
VOID LbpMatchPayload(PBUS_DEVICE Device) { }
NTSTATUS LbpStartMessages(PBUS_DEVICE Device, PCM_RESOURCE_LIST Raw, PCM_RESOURCE_LIST Translated) { return STATUS_SUCCESS; }
AML_NODE *LbpFindFunction(AML_NODE *Root, ULONG Address) { return NULL; }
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
    Bridge.Pci = TRUE;
    Bridge.BusNumber = 1;
    Bus.Fdo = Bus.Pci = Bus.Started = TRUE;
    Bus.Physical = &BusObject;
    Bus.Bridge = &Bridge;
    Bus.BusNumber = Bus.LastBus = BUS;
    InitializeListHead(&Bus.Children);
    Writes = Deleted = Asked = 0;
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
    PIO_RESOURCE_DESCRIPTOR None;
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
    /* A bridge may forward no ports, and a function that has memory as well can do without them */
    None = Take(List, &At);
    HOST_CHECK(None->Type == CmResourceTypeNull && None->Option == IO_RESOURCE_ALTERNATIVE);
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
    HOST_CHECK(Function->Config.Command == (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER));
    HOST_CHECK(Function->Config.u.type0.BaseAddresses[1] == PCI_ADDRESS_IO_SPACE);
    HOST_CHECK(Start(Device, Low, RTL_NUMBER_OF(Low)) == STATUS_SUCCESS);
    HOST_CHECK(Function->Config.Command == (DECODES | PCI_ENABLE_BUS_MASTER));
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
    HOST_CHECK(Function->Config.Command == (DECODES | PCI_ENABLE_BUS_MASTER));
    HOST_CHECK(Start(Device, Moved, RTL_NUMBER_OF(Moved)) == STATUS_SUCCESS);
    HOST_CHECK(Function->Config.u.type0.BaseAddresses[0] == 0x81000000 && Function->Config.Command == (DECODES | PCI_ENABLE_BUS_MASTER));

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

int
main(void)
{
    TestPort(PciExpressRootPort);
    TestPort(PciExpressDownstreamSwitchPort);
    TestPort(PciExpressToPciXBridge);
    TestPlug();
    TestSilence();
    TestBroken();
    TestOffer();
    TestPlace();
    TestDebugger();
    return HOST_CHECK_DONE();
}
