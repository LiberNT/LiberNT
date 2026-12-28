/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A faulty firmware object concerns its own device and no other one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml_host.h"
#include "memio.h"
#include <wdmguid.h>
#include <poclass.h>

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes) { return STATUS_OBJECT_NAME_NOT_FOUND; }
static int LbpNotify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code) { return 1; }

static HAL_ACPI_PCI_ROUTE_ENTRY *LbpRoutes;
static LONG LbpRouteCount;
static HAL_ACPI_PCI_ROOT_INFO Roots[4];
static ULONG RootCount, Children, LinkCount, Allowed = MAXULONG;
static AML_NODE *Links[4];

static NTSTATUS LbpLoadNamespace(VOID) { return STATUS_SUCCESS; }
static VOID LbpRefreshSerial(AML_NODE *Root) { }
static NTSTATUS LbpReadRoutes(AML_NODE *Namespace, HAL_ACPI_PCI_ROUTE_ENTRY **Routes, PULONG Count) { return STATUS_SUCCESS; }
BOOLEAN NTAPI LbpRoute(ULONG Segment, UCHAR Number, UCHAR Device, UCHAR Function, UCHAR Pin, PULONG Gsi, PUCHAR Polarity, PUCHAR Trigger) { return FALSE; }
VOID NTAPI HalpSetPciRoutingMap(const HAL_ACPI_PCI_ROUTE_ENTRY *Routes, ULONG Count) { HOST_CHECK(0); }
VOID NTAPI HalpRegisterPciRouteQuery(PHAL_ACPI_PCI_ROUTE_QUERY Query) { HOST_CHECK(0); }
VOID NTAPI HalpSetAcpiInterruptShape(ULONG Gsi, UCHAR Polarity, UCHAR Trigger) { }
VOID NTAPI HalpConfigurePciRootBridge(const HAL_ACPI_PCI_ROOT_INFO *Root) { Roots[RootCount++] = *Root; }
PBUS_DEVICE LbpController(AML_NODE *Node) { return NULL; }
VOID LbpCreateButton(PBUS_DEVICE Device, ULONG Caps) { HOST_CHECK(0); }
VOID LbpCreateThermal(PBUS_DEVICE Device) { HOST_CHECK(0); }

VOID
LbpRememberLink(AML_NODE *Node, const AML_VALUE *Settings)
{
    ULONG I;

    HOST_CHECK(Settings->Kind == AmlBuffer);
    for (I = 0; I < LinkCount && Links[I] != Node; ++I)
        ;
    if (I == LinkCount)
        Links[LinkCount++] = Node;
}

NTSTATUS
LbpCreateChild(PBUS_DEVICE Parent, PBUS_DEVICE *Child)
{
    *Child = NULL;
    if (Children == Allowed)
        return STATUS_INSUFFICIENT_RESOURCES;
    ++Children;
    *Child = calloc(1, sizeof(**Child));
    (*Child)->Parent = Parent;
    InsertTailList(&Parent->Children, &(*Child)->Link);
    return STATUS_SUCCESS;
}

#include "ntos/bus/acpiids.c"
#include "faulty_resources.h"
#include "faulty_devices.h"

static NTSTATUS
Scan(VOID)
{
    NTSTATUS Status;

    KeWaitForSingleObject(&Bus.Lock, Executive, KernelMode, FALSE, NULL);
    Status = LbpScanAcpi(&Bus, TRUE);
    KeReleaseMutex(&Bus.Lock, FALSE);
    return Status;
}

static VOID
Forget(VOID)
{
    while (!IsListEmpty(&Bus.Children))
    {
        PBUS_DEVICE Child = CONTAINING_RECORD(RemoveHeadList(&Bus.Children), BUS_DEVICE, Link);

        Child->Node->Binding = NULL;
        if (Child->FirmwareRequirements)
            ExFreePoolWithTag(Child->FirmwareRequirements, BUS_TAG);
        if (Child->Resources)
            ExFreePoolWithTag(Child->Resources, BUS_TAG);
        if (Child->Names)
            ExFreePoolWithTag(Child->Names, BUS_TAG);
        free(Child);
    }
    LbpNamespace->Binding = NULL;
    Children = RootCount = 0;
}

static VOID
CheckPorts(PCSTR Path, ULONG Count)
{
    static const ULONG Ports[] = {0x80, 0x84};
    PBUS_DEVICE Device = Firmware(Path)->Binding;
    ULONG I, Found = 0;

    HOST_CHECK_MSG(Device != NULL, "%s", Path);
    if (!Device)
        return;
    if (Device->Resources)
        Found = Device->Resources->List->PartialResourceList.Count;
    HOST_CHECK_MSG(Found == Count, "%s has %u resources", Path, Found);
    for (I = 0; I < Found && I < Count; ++I)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Port = &Device->Resources->List->PartialResourceList.PartialDescriptors[I];

        HOST_CHECK_MSG(Port->Type == CmResourceTypePort && Port->u.Port.Start.QuadPart == Ports[I] && Port->u.Port.Length == 1, "%s", Path);
    }
}

/* An interrupt link that no table defines takes only its own route away */
static VOID
CheckRoutes(VOID)
{
    HAL_ACPI_PCI_ROUTE_ENTRY *Routes = NULL;
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_VALUE Table = {0};
    ULONG Count = 0;

    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    HOST_CHECK(LbpValue(&Context, Firmware("\\_SB.PCIF"), "_PRT", &Table) && Table.Kind == AmlPackage && Table.Size == 3);
    if (Table.Kind == AmlPackage)
        HOST_CHECK(LbpBusRoutes(&Context, &Table, 0, 0, &Routes, &Count) == STATUS_SUCCESS);
    HOST_CHECK(Count == 2 && Routes[0].Device == 1 && Routes[0].Gsi == 33 && Routes[1].Device == 2 && Routes[1].Gsi == 34);
    HOST_CHECK(LinkCount == 1);
    if (Routes)
        ExFreePoolWithTag(Routes, BUS_TAG);
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
}

static VOID
CheckOsc(VOID)
{
    static const struct
    {
        ULONG Calls, Status, Requested, Granted;
        BOOLEAN Failed;
    } Cases[] =
    {
        {2, 0, 29, 29, FALSE},
        {2, 16, 0, 0, FALSE},
        {1, 3, 29, 0, TRUE},
        {1, 0, 29, 0, TRUE},
        {2, 4, 29, 0, TRUE},
        {2, 8, 29, 0, TRUE},
        {2, 0, 29, 0, TRUE},
        {2, 0, 29, 0, TRUE},
        {2, 16, 29, 0, FALSE},
        {2, 0, 29, 29, FALSE},
        {2, 0, 29, 0, TRUE},
        {2, 16, 29, 0, FALSE},
        {2, 0, 0, 0, FALSE},
        {2, 0, 0, 0, FALSE},
        {2, 0, 0, 0, FALSE},
        {2, 0, 0, 0, FALSE},
        {2, 16, 29, 0, FALSE},
        {2, 0, 21, 21, FALSE},
        {2, 16, 29, 21, FALSE},
        {2, 0, 0, 0, FALSE},
        {2, 0, 29, 29, FALSE},
        {2, 16, 0, 0, FALSE},
    };
    AML_NODE *Mode = Firmware("\\_SB.PCIF.MODE"), *Calls = Firmware("\\_SB.PCIF.CALL");
    ULONG I;

    for (I = 0; I < RTL_NUMBER_OF(Cases); ++I)
    {
        const HAL_ACPI_PCI_OSC_INFO *Osc = &Roots[1].Osc;

        Mode->Value.Number = I;
        Calls->Value.Number = 0;
        HOST_CHECK(Scan() == STATUS_SUCCESS && RootCount == 2);
        HOST_CHECK(!Roots[0].Osc.Evaluated && !Roots[0].Osc.ControlGranted);
        HOST_CHECK(Osc->Evaluated && Osc->SupportSet == 0x17);
        HOST_CHECK(Osc->Failed == Cases[I].Failed);
        HOST_CHECK(Osc->StatusFlags == Cases[I].Status);
        HOST_CHECK(Osc->ControlRequest == Cases[I].Requested);
        HOST_CHECK(Osc->ControlGranted == Cases[I].Granted);
        HOST_CHECK(((PBUS_DEVICE)Firmware("\\_SB.PCIF")->Binding)->NativeExpress == !!(Cases[I].Granted & HAL_ACPI_OSC_CONTROL_EXPRESS_CAP));
        HOST_CHECK(((PBUS_DEVICE)Firmware("\\_SB.PCIF")->Binding)->NativeAer == !!(Cases[I].Granted & HAL_ACPI_OSC_CONTROL_NATIVE_AER));
        HOST_CHECK(((PBUS_DEVICE)Firmware("\\_SB.PCIF")->Binding)->NativePme == !!(Cases[I].Granted & HAL_ACPI_OSC_CONTROL_NATIVE_PME));
        HOST_CHECK(Scan() == STATUS_SUCCESS && RootCount == 2);
        HOST_CHECK(Calls->Value.Number == Cases[I].Calls);
        Forget();
    }
}

int
main(void)
{
    static const PCSTR Present[] = {"\\_SB.STA1", "\\_SB.UIDF", "\\_SB.CIDF", "\\_SB.ADRF", "\\_SB.PINS", "\\_SB.DEPM", "\\_SB.DEPF", "\\_SB.DEPN",
                                    "\\_SB.DEPU", "\\_SB.PCIA", "\\_SB.PCIF", "\\_SB.LAST"};
    static const PCSTR Missing[] = {"\\_SB.STAF", "\\_SB.STAT", "\\_SB.STA0", "\\_SB.HIDF", "\\_SB.DEPG", "\\_SB.DEPX"};
    PBUS_DEVICE Root;
    ULONG I, Total;

    LoadFirmware(TEST_AML);
    KeInitializeMutex(&Bus.Lock, 0);
    InitializeListHead(&Bus.Children);

    HOST_CHECK(Scan() == STATUS_SUCCESS);
    CheckPorts("\\_SB.CRSN", 0);
    CheckPorts("\\_SB.CRSF", 0);
    CheckPorts("\\_SB.CRSE", 0);
    CheckPorts("\\_SB.CRSX", 1);
    CheckPorts("\\_SB.CRST", 1);
    CheckPorts("\\_SB.CRSH", 2);
    for (I = 0; I < RTL_NUMBER_OF(Present); ++I)
        HOST_CHECK_MSG(Firmware(Present[I])->Binding != NULL, "%s is missing", Present[I]);
    for (I = 0; I < RTL_NUMBER_OF(Missing); ++I)
        HOST_CHECK_MSG(!Firmware(Missing[I])->Binding, "%s is there", Missing[I]);
    HOST_CHECK(Bus.Node == LbpNamespace && LbpNamespace->Binding == &Bus);

    Root = Firmware("\\_SB.PCIA")->Binding;
    HOST_CHECK(Root && Root->Segment == 2 && Root->BusNumber == 0x80 && Root->LastBus == 0x8f);
    HOST_CHECK(RootCount == 2 && Roots[0].Segment == 2 && Roots[0].Bus == 0x80 && Roots[0].BusEnd == 0x8f);
    HOST_CHECK(RootCount == 2 && !Roots[1].Segment && !Roots[1].Bus && Roots[1].BusEnd == MAXUCHAR);

    CheckRoutes();

    /* Without memory the scan does not count, wherever it stops */
    Total = Children;
    Forget();
    for (I = 0; I < Total; ++I)
    {
        Allowed = I;
        HOST_CHECK(Scan() == STATUS_INSUFFICIENT_RESOURCES && !LbpNamespace->Binding);
        Forget();
    }
    Allowed = MAXULONG;
    HOST_CHECK(Scan() == STATUS_SUCCESS && Children == Total);
    Forget();

    CheckOsc();
    LbpFreeHeap(&LbpNamespaceHeap);
    return HOST_CHECK_DONE();
}
