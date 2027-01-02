/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI children across PCI bus enumeration, hotplug and removal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml_host.h"
#include "memio.h"
#include <wdmguid.h>
#include <poclass.h>

#define ROOT "\\_SB.PCI0"
#define PORT ROOT ".PORT"
#define CARD PORT ".CARD"
#define MIDDLE PORT ".CHA0"

static HAL_ACPI_PCI_ROUTE_ENTRY *LbpRoutes;
static LONG LbpRouteCount;
static PBUS_DEVICE LbpFunctions;
static BUS_DEVICE Pci, Behind;
static DEVICE_OBJECT AcpiObject, PciObject, BehindObject;
static PDEVICE_OBJECT Asked, Invalidated[16];
static ULONG Requests, References, Deleted;
static BOOLEAN CardInstalled = TRUE;

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes) { return STATUS_OBJECT_NAME_NOT_FOUND; }
static NTSTATUS LbpLoadNamespace(VOID) { return STATUS_SUCCESS; }
static VOID LbpRefreshSerial(AML_NODE *Root) { }
static NTSTATUS LbpReadRoutes(AML_NODE *Namespace, HAL_ACPI_PCI_ROUTE_ENTRY **Routes, PULONG Count) { return STATUS_SUCCESS; }
BOOLEAN NTAPI LbpRoute(ULONG Segment, UCHAR Number, UCHAR Device, UCHAR Function, UCHAR Pin, PULONG Gsi, PUCHAR Polarity, PUCHAR Trigger) { return FALSE; }
VOID NTAPI HalpSetPciRoutingMap(const HAL_ACPI_PCI_ROUTE_ENTRY *Routes, ULONG Count) { HOST_CHECK(0); }
VOID NTAPI HalpRegisterPciRouteQuery(PHAL_ACPI_PCI_ROUTE_QUERY Query) { HOST_CHECK(0); }
VOID NTAPI HalpSetAcpiInterruptShape(ULONG Gsi, UCHAR Polarity, UCHAR Trigger) { }
VOID NTAPI HalpConfigurePciRootBridge(const HAL_ACPI_PCI_ROOT_INFO *Root) { }
VOID LbpCreateButton(PBUS_DEVICE Device, ULONG Caps) { HOST_CHECK(0); }
VOID LbpCreateThermal(PBUS_DEVICE Device) { HOST_CHECK(0); }
VOID LbpRememberLink(AML_NODE *Node, const AML_VALUE *Settings) { HOST_CHECK(0); }
VOID LbpCreateWake(PBUS_DEVICE Device) { }
VOID LbpResetWake(PBUS_DEVICE Device) { HOST_CHECK(LbpAmlOwned()); }
VOID LbpStopWake(PBUS_DEVICE Device) { }
POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT Object, POWER_STATE_TYPE Type, POWER_STATE State)
{
    HOST_CHECK(Type == DevicePowerState && State.DeviceState == PowerDeviceD3);
    return State;
}
BOOLEAN LbpDebuggerPath(PBUS_DEVICE Device) { return FALSE; }
BOOLEAN LbpBootPath(PBUS_DEVICE Device) { return FALSE; }
NTSTATUS LbpSetFunctionPower(PBUS_DEVICE Device, DEVICE_POWER_STATE State, POWER_ACTION Action)
{
    HOST_CHECK(!Device->Started && State == PowerDeviceD3 && Action == PowerActionNone);
    return STATUS_SUCCESS;
}
VOID LbpStopMessages(PBUS_DEVICE Device) { }
VOID LbpFreeMessages(PBUS_DEVICE Device) { }
VOID LbpAcquireCooling(VOID) { }
VOID LbpResumeWaiting(PBUS_DEVICE Bus) { }
VOID LbpReleaseCooling(VOID) { }
VOID LbpForgetCooling(PBUS_DEVICE Device) { }
VOID LbpPrepareBridges(PBUS_DEVICE Device, PLIST_ENTRY Last) { }
VOID LbpLimitPayload(PBUS_DEVICE Device) { HOST_CHECK(0); }
VOID LbpWaitForFunction(ULONG Milliseconds) { HOST_CHECK(0); }
BOOLEAN LbpAwake(PBUS_DEVICE Device) { HOST_CHECK(Device == Behind.Bridge && Device->Lock.OwnerThread); return TRUE; }
VOID LbpSendNotify(AML_NODE *Node, ULONGLONG Code) { HOST_CHECK(LbpAmlOwned()); }
static VOID LbpStopGpioWaits(PBUS_DEVICE Device) { }
BOOLEAN LbpRegionRegistration(PBUS_DEVICE Bus, AML_NODE *Node, ULONG Space, BOOLEAN Available) { HOST_CHECK(0); return FALSE; }
VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost) { }
VOID NTAPI IoRequestDeviceEject(PDEVICE_OBJECT Object) { Asked = Object; }

VOID NTAPI
IoInvalidateDeviceRelations(PDEVICE_OBJECT Object, DEVICE_RELATION_TYPE Type)
{
    HOST_CHECK(Type == BusRelations && Object && Requests < RTL_NUMBER_OF(Invalidated));
    if (Requests < RTL_NUMBER_OF(Invalidated))
        Invalidated[Requests++] = Object;
}

LONG_PTR FASTCALL
ObfReferenceObject(PVOID Object)
{
    ++References;
    return ++((PDEVICE_OBJECT)Object)->ReferenceCount;
}

LONG_PTR FASTCALL
ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(References && ((PDEVICE_OBJECT)Object)->ReferenceCount > 0);
    --References;
    return --((PDEVICE_OBJECT)Object)->ReferenceCount;
}

VOID NTAPI
IoDeleteDevice(PDEVICE_OBJECT Object)
{
    PBUS_DEVICE Device = Object->DeviceExtension;

    HOST_CHECK(!Object->ReferenceCount && !Device->Node);
    HOST_CHECK(!Device->Reported || Device->RemoveLock.Common.IoCount == 0);
    ++Deleted;
    ExFreePool(Object);
}

#include "ntos/bus/acpiids.c"
#include "faulty_devices.h"
#include "companion_eval.h"
#include "companion_acpi.h"
#include "ntos/bus/slot.c"
#include "ntos/bus/bus.c"

VOID LbpFindMessages(PBUS_DEVICE Device) { }
VOID LbpReadPowerAbility(PBUS_DEVICE Device) { }
static NTSTATUS LbpPciResources(PBUS_DEVICE Device) { return STATUS_SUCCESS; }

#include "companion_pci.h"

static VOID
Initialize(PBUS_DEVICE Parent, PDEVICE_OBJECT Object, BOOLEAN IsPci)
{
    Object->DeviceExtension = Parent;
    LbpInitialize(Object, IsPci, TRUE);
    Parent->Physical = Object;
    Parent->Started = TRUE;
}

ULONG NTAPI
HalGetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Number, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    PCI_COMMON_HEADER Header = {0};

    HOST_CHECK(Type == PCIConfiguration && !Offset && Length <= sizeof(Header));
    if (Number == Pci.BusNumber && Slot == 15)
        Header.HeaderType = PCI_BRIDGE_TYPE;
    else if (!CardInstalled || Number != Behind.BusNumber || Slot)
        return 0;
    Header.VendorID = 0x1B36;
    Header.DeviceID = Header.HeaderType + 1;
    RtlCopyMemory(Buffer, &Header, Length);
    return Length;
}

static NTSTATUS
Query(PBUS_DEVICE Device, DEVICE_RELATION_TYPE Type, PDEVICE_RELATIONS *List)
{
    IO_STACK_LOCATION Stack = {.MinorFunction = IRP_MN_QUERY_DEVICE_RELATIONS};
    IRP Irp = {0};
    NTSTATUS Status;

    Stack.Parameters.QueryDeviceRelations.Type = Type;
    Irp.IoStatus.Information = (ULONG_PTR)*List;
    Irp.IoStatus.Status = *List ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;
    Status = Device->Fdo ? LbpRelations(Device, &Irp, Type) : LbpPdo(Device, &Irp, &Stack);
    *List = (PVOID)Irp.IoStatus.Information;
    HOST_CHECK(!Bus.Lock.OwnerThread && !Pci.Lock.OwnerThread && !Behind.Lock.OwnerThread && !Device->Lock.OwnerThread);
    HOST_CHECK(Bus.RemoveLock.Common.IoCount == 1 && !LbpAmlOwned());
    return Status;
}

static VOID
Check(PDEVICE_RELATIONS List, PCSTR const *Names, ULONG Count)
{
    HOST_CHECK_MSG(List && List->Count == Count, "got %u, expected %u", List ? List->Count : MAXULONG, Count);
    if (!List)
        return;
    for (ULONG I = 0; I < List->Count; ++I)
    {
        PBUS_DEVICE Child = List->Objects[I]->DeviceExtension;

        HOST_CHECK(Child->Reported && !Child->Missing && !Child->Absent);
        HOST_CHECK(!(Child->Self->Flags & DO_DEVICE_INITIALIZING));
        if (I < Count)
            HOST_CHECK_MSG(Child->Node == Firmware(Names[I]), "child %u expected %s", I, Names[I]);
        ObDereferenceObject(Child->Self);
    }
    ExFreePool(List);
}

#define CHECK_LIST(List, ...) do { const PCSTR Paths[] = {__VA_ARGS__}; Check(List, Paths, RTL_NUMBER_OF(Paths)); } while (0)

static VOID
Refresh(VOID)
{
    PDEVICE_RELATIONS List = NULL;

    HOST_CHECK(Query(&Bus, BusRelations, &List) == STATUS_SUCCESS);
    CHECK_LIST(List, ROOT);
}

static VOID
Notify(PCSTR Name, ULONG Code)
{
    AML_CONTEXT Context = {.Root = LbpNamespace};

    Requests = 0;
    Asked = NULL;
    LbpAcquireAml();
    HOST_CHECK(LbpNotify(&Context, Firmware(Name), Code));
    LbpReleaseAml();
    if (Code != 3)
    {
        HOST_CHECK(Bus.Rescan && Requests && Invalidated[0] == Bus.Physical);
        Refresh();
    }
}

static BOOLEAN
Invalid(PBUS_DEVICE Device)
{
    for (ULONG I = 0; I < Requests; ++I)
        if (Invalidated[I] == Device->Self)
            return TRUE;
    return FALSE;
}

static VOID
Remove(PBUS_DEVICE Device, BOOLEAN Surprise)
{
    IRP Irp = {0};
    IO_STACK_LOCATION Stack = {.MajorFunction = IRP_MJ_PNP, .MinorFunction = IRP_MN_SURPRISE_REMOVAL};

    Irp.Tail.Overlay.CurrentStackLocation = &Stack;
    if (Surprise)
        HOST_CHECK(LbpDispatch(Device->Self, &Irp) == STATUS_SUCCESS);
    Stack.MinorFunction = IRP_MN_REMOVE_DEVICE;
    HOST_CHECK(LbpDispatch(Device->Self, &Irp) == STATUS_SUCCESS);
}

static VOID
Eject(PBUS_DEVICE Device)
{
    IRP Irp = {0};
    IO_STACK_LOCATION Stack = {.MajorFunction = IRP_MJ_PNP, .MinorFunction = IRP_MN_EJECT};

    Irp.Tail.Overlay.CurrentStackLocation = &Stack;
    HOST_CHECK(LbpDispatch(Device->Self, &Irp) == STATUS_SUCCESS);
}

static NTSTATUS
Unplug(PVOID Context)
{
    Remove(Context, TRUE);
    return STATUS_SUCCESS;
}

static PBUS_DEVICE
Enumerate(PBUS_DEVICE Parent, PCSTR Name)
{
    PDEVICE_RELATIONS List = NULL;
    PBUS_DEVICE Device;

    HOST_CHECK(Query(Parent, BusRelations, &List) == STATUS_SUCCESS);
    HOST_CHECK(List && List->Count == 1);
    if (!List || !List->Count)
        return NULL;
    Device = List->Objects[0]->DeviceExtension;
    CHECK_LIST(List, Name);
    return Device;
}

static VOID
CheckPort(PBUS_DEVICE Port, BOOLEAN Present)
{
    PDEVICE_RELATIONS List = NULL;

    HOST_CHECK(Query(&Behind, BusRelations, &List) == STATUS_SUCCESS);
    HOST_CHECK(Query(Port, BusRelations, &List) == STATUS_SUCCESS);
    if (Present)
        CHECK_LIST(List, CARD, ROOT ".DUP0.CHD1", PORT ".CHZ0", MIDDLE, PORT ".CHM0");
    else
        CHECK_LIST(List, CARD, ROOT ".DUP0.CHD1", PORT ".CHZ0", PORT ".CHM0");
}

static VOID
CheckCard(PBUS_DEVICE Card, BOOLEAN Present)
{
    PDEVICE_RELATIONS List = NULL;

    HOST_CHECK(Query(Card, BusRelations, &List) == STATUS_SUCCESS);
    if (Present)
        CHECK_LIST(List, CARD ".CHD0");
    else
        Check(List, NULL, 0);
}

static VOID
CheckChanges(PBUS_DEVICE Port, PBUS_DEVICE Card)
{
    for (ULONG Code = 0; Code < 2; ++Code)
    {
        PBUS_DEVICE Middle = Firmware(MIDDLE)->Binding, Lower = Firmware(CARD ".CHD0")->Binding;
        PDEVICE_RELATIONS List = NULL;

        if (!Middle || !Lower)
        {
            HOST_CHECK(0);
            return;
        }
        Notify(MIDDLE, 3);
        HOST_CHECK(Asked == Middle->Self);
        Notify(CARD, 3);
        HOST_CHECK(Asked == Card->Self);
        Firmware(MIDDLE ".STAT")->Value.Number = 0;
        Notify(MIDDLE, Code);
        HOST_CHECK(Invalid(Port));
        HostPoolFailAfter = 0;
        HOST_CHECK(Query(Port, BusRelations, &List) == STATUS_INSUFFICIENT_RESOURCES);
        HostPoolFailAfter = -1;
        HOST_CHECK(!List && Middle->Absent && !Middle->Missing);
        CheckPort(Port, FALSE);
        HOST_CHECK(Middle->Missing);
        Remove(Middle, TRUE);
        HOST_CHECK(!Firmware(MIDDLE)->Binding);
        Firmware(MIDDLE ".STAT")->Value.Number = 15;
        Notify(PORT, Code);
        HOST_CHECK(Invalid(Port));
        CheckPort(Port, TRUE);
        Firmware(CARD ".STAT")->Value.Number = 0;
        Notify(CARD, Code);
        HOST_CHECK(Invalid(Card));
        CheckCard(Card, FALSE);
        HOST_CHECK(Lower->Missing);
        Remove(Lower, FALSE);
        HOST_CHECK(!Firmware(CARD ".CHD0")->Binding);
        Firmware(CARD ".STAT")->Value.Number = 15;
        Notify(CARD, Code);
        HOST_CHECK(Invalid(Card));
        CheckCard(Card, TRUE);
    }
}

static VOID
CheckFailures(VOID)
{
    ULONG Total = HostPoolAllocations, Outstanding = Total - HostPoolFrees;
    NTSTATUS Status;

    Bus.Rescan = TRUE;
    KeWaitForSingleObject(&Bus.Lock, Executive, KernelMode, FALSE, NULL);
    HOST_CHECK(LbpRefreshAcpi(&Bus) == STATUS_SUCCESS);
    Total = HostPoolAllocations - Total;
    while (!IsListEmpty(&Bus.Children))
        LbpDeleteChild(CONTAINING_RECORD(Bus.Children.Blink, BUS_DEVICE, Link));
    KeReleaseMutex(&Bus.Lock, FALSE);
    HOST_CHECK(!References && HostPoolAllocations - HostPoolFrees == Outstanding);
    for (ULONG I = 0; I < Total; ++I)
    {
        Bus.Rescan = TRUE;
        HostPoolFailAfter = I;
        KeWaitForSingleObject(&Bus.Lock, Executive, KernelMode, FALSE, NULL);
        Status = LbpRefreshAcpi(&Bus);
        HostPoolFailAfter = -1;
        HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "allocation %u status %x", I, Status);
        if (!NT_SUCCESS(Status))
            HOST_CHECK(Bus.Rescan && IsListEmpty(&Bus.Children));
        while (!IsListEmpty(&Bus.Children))
            LbpDeleteChild(CONTAINING_RECORD(Bus.Children.Blink, BUS_DEVICE, Link));
        KeReleaseMutex(&Bus.Lock, FALSE);
        HOST_CHECK(!References && HostPoolAllocations - HostPoolFrees == Outstanding);
    }
}

int
main(void)
{
    PBUS_DEVICE Root, Port, Card, Child;
    PDEVICE_RELATIONS List = NULL, Old;
    ULONG Before;

    LoadFirmware(TEST_AML);
    Initialize(&Bus, &AcpiObject, FALSE);
    Initialize(&Pci, &PciObject, TRUE);
    Initialize(&Behind, &BehindObject, TRUE);
    Behind.BusNumber = 2;
    InitializeListHead(&LbpWaiters);
    CheckFailures();
    Bus.Rescan = TRUE;
    Refresh();
    Root = Firmware(ROOT)->Binding;
    Pci.Node = Root->Node;
    HOST_CHECK(!Firmware(PORT)->Binding && !Firmware(CARD)->Binding && !Firmware(ROOT ".NONE")->Binding);
    HOST_CHECK(Query(Root, BusRelations, &List) == STATUS_SUCCESS);
    CHECK_LIST(List, ROOT ".BASE");
    for (LONG Failure = 0; Failure < 2; ++Failure)
    {
        KeWaitForSingleObject(&Pci.Lock, Executive, KernelMode, FALSE, NULL);
        HostPoolFailAfter = Failure;
        HOST_CHECK(LbpScanPci(&Pci) == STATUS_INSUFFICIENT_RESOURCES);
        HostPoolFailAfter = -1;
        HOST_CHECK(IsListEmpty(&Pci.Children) && !PciObject.ReferenceCount && !LbpFunctions);
        while (!IsListEmpty(&Pci.Children))
            LbpDeleteChild(CONTAINING_RECORD(Pci.Children.Blink, BUS_DEVICE, Link));
        KeReleaseMutex(&Pci.Lock, FALSE);
    }
    Port = Enumerate(&Pci, PORT);
    if (!Port)
        return HOST_CHECK_DONE();
    Port->Started = TRUE;
    Behind.Node = Port->Node;
    Behind.Bridge = Port;
    Card = Enumerate(&Behind, CARD);
    if (!Card)
        return HOST_CHECK_DONE();
    HOST_CHECK(Card->BusNumber == 2 && Card->Ejectable);
    List = NULL;
    HOST_CHECK(Query(Card, BusRelations, &List) == STATUS_NOT_SUPPORTED && !List);
    HOST_CHECK(Query(&Behind, BusRelations, &List) == STATUS_SUCCESS);
    Old = List;
    Before = References;
    HostPoolFailAfter = 0;
    HOST_CHECK(Query(Port, BusRelations, &List) == STATUS_INSUFFICIENT_RESOURCES);
    HostPoolFailAfter = -1;
    HOST_CHECK(List == Old && List->Count == 1 && References == Before);
    CHECK_LIST(List, CARD);
    CheckPort(Port, TRUE);
    Card->Started = TRUE;
    CheckCard(Card, TRUE);
    Child = Firmware(CARD ".CHD0")->Binding;
    HOST_CHECK(Child && !Child->Names->Number);
    if (Child && Child->Reported)
    {
        List = NULL;
        HOST_CHECK(Query(Card, EjectionRelations, &List) == STATUS_NOT_SUPPORTED && !List);
        HOST_CHECK(Query(Card, RemovalRelations, &List) == STATUS_NOT_SUPPORTED && !List);
        CheckChanges(Port, Card);
        Child = Firmware(CARD ".CHD0")->Binding;
        Remove(Child, FALSE);
        Remove(Card, FALSE);
        HOST_CHECK(!Card->Started && !Firmware(CARD ".CHD0")->Binding);
        HOST_CHECK(!Card->Self->ReferenceCount);
        List = NULL;
        HOST_CHECK(Query(Card, BusRelations, &List) == STATUS_NOT_SUPPORTED && !List);
        Card->Started = TRUE;
        Refresh();
        CheckCard(Card, TRUE);
        Child = Firmware(CARD ".CHD0")->Binding;
        CardInstalled = FALSE;
        List = NULL;
        HOST_CHECK(Query(&Behind, BusRelations, &List) == STATUS_SUCCESS);
        Check(List, NULL, 0);
        HOST_CHECK(Card->Absent && Card->Missing);
        CardInstalled = TRUE;
        List = NULL;
        HOST_CHECK(Query(&Behind, BusRelations, &List) == STATUS_SUCCESS);
        Check(List, NULL, 0);
        HOST_CHECK(Behind.Rescan);
        Requests = 0;
        if (Child)
        {
            PEER Peer = {0};

            Remove(Child, TRUE);
            HOST_CHECK(NT_SUCCESS(IoAcquireRemoveLock(&Child->RemoveLock, &Peer)));
            StartPeer(&Peer, Unplug, Card);
            HOST_CHECK(!Peer.Done && Child->RemoveLock.Common.Removed);
            HOST_CHECK(!Bus.Lock.OwnerThread && !Behind.Lock.OwnerThread);
            IoReleaseRemoveLock(&Child->RemoveLock, &Peer);
            HOST_CHECK(JoinPeer(&Peer) == STATUS_SUCCESS);
        }
        else
            Remove(Card, TRUE);
        HOST_CHECK(!Firmware(CARD ".CHD0")->Binding && !BehindObject.ReferenceCount);
        HOST_CHECK(!Behind.Rescan && Invalid(&Behind));
        Behind.BusNumber = 5;
        Card = Enumerate(&Behind, CARD);
        if (!Card)
            return HOST_CHECK_DONE();
        Card->Started = TRUE;
        Refresh();
        CheckPort(Port, TRUE);
        CheckCard(Card, TRUE);
        HOST_CHECK(Card->BusNumber == 5 && Card->Node == Firmware(CARD));
        Notify(CARD, 3);
        HOST_CHECK(Asked == Card->Self);
        Child = Firmware(CARD ".CHD0")->Binding;
        if (Child)
            Remove(Child, FALSE);
        Remove(Card, FALSE);
        CardInstalled = FALSE;
        Eject(Card);
        HOST_CHECK(Card->Absent && Invalid(&Behind) && !Firmware(CARD ".STAT")->Value.Number);
        List = NULL;
        HOST_CHECK(Query(&Behind, BusRelations, &List) == STATUS_SUCCESS);
        Check(List, NULL, 0);
        Remove(Card, FALSE);
        HOST_CHECK(IsListEmpty(&Behind.Children) && !BehindObject.ReferenceCount);
        Refresh();
        Child = Firmware(MIDDLE)->Binding;
        Notify(MIDDLE, 3);
        HOST_CHECK(Child && Asked == Child->Self);
        if (Child)
        {
            Eject(Child);
            HOST_CHECK(!Firmware(MIDDLE ".STAT")->Value.Number && Bus.Rescan && Invalid(&Bus));
            Refresh();
            HOST_CHECK(Invalid(Port));
            List = NULL;
            HOST_CHECK(Query(Port, BusRelations, &List) == STATUS_SUCCESS);
            CHECK_LIST(List, ROOT ".DUP0.CHD1", PORT ".CHZ0", PORT ".CHM0");
            HOST_CHECK(Child->Missing);
            Remove(Child, FALSE);
        }
    }
    Behind.Missing = Pci.Missing = Bus.Missing = TRUE;
    Port->Started = FALSE;
    LbpDeleteChildren(&Behind);
    LbpDeleteChildren(&Pci);
    LbpDeleteChildren(&Bus);
    HOST_CHECK(!LbpFunctions && !References && Deleted);
    LbpDetachNode(&Bus);
    LbpFreeHeap(&LbpNamespaceHeap);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
