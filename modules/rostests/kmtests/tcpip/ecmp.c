/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the IPv4 route table and neighbor cache on controlled links
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "precomp.h"
#include <icmp.h>
#include <nldef.h>
#include "../../../../drivers/network/inet/entities.h"

PIP_INTERFACE Loopback;
LIST_ENTRY InterfaceListHead, NetTableListHead;
KSPIN_LOCK InterfaceListLock, NetTableListLock;
static IP_INTERFACE Links[2];
static UCHAR Placement[4096];
static LONG Active, References;
static UINT Changes, Unexpected;
static ULONG Probes;

BOOLEAN IPReferenceInterface(PIP_INTERFACE Interface)
{
    if (!ExAcquireRundownProtection(&Interface->Rundown))
        return FALSE;
    InterlockedIncrement(&References);
    return TRUE;
}

VOID IPDereferenceInterface(PIP_INTERFACE Interface)
{
    LONG Remaining = InterlockedDecrement(&References);

    ASSERT(Remaining >= 0);
    ExReleaseRundownProtection(&Interface->Rundown);
}

BOOLEAN AddrIsEqual(PIP_ADDRESS Left, PIP_ADDRESS Right)
{
    return Left->Type == Right->Type && Left->Address.IPv4Address == Right->Address.IPv4Address;
}

BOOLEAN AddrIsUnspecified(PIP_ADDRESS Address)
{
    return !Address->Address.IPv4Address;
}

BOOLEAN IsInterfaceOperational(PIP_INTERFACE Interface)
{
    return ReadBooleanAcquire(&Interface->Registered);
}

BOOLEAN IsInterfaceAddress(PIP_INTERFACE Interface, PIP_ADDRESS Address)
{
    return AddrIsEqual(&Interface->Unicast, Address);
}

PIP_INTERFACE IPLocateUnicastInterface(PIP_ADDRESS Address)
{
    for (UINT i = 0; i < RTL_NUMBER_OF(Links); ++i)
        if (IsInterfaceAddress(&Links[i], Address) && IPReferenceInterface(&Links[i]))
            return &Links[i];
    return NULL;
}

PIP_INTERFACE AddrLocateInterface(PIP_ADDRESS Address)
{
    return IPLocateUnicastInterface(Address);
}

BOOLEAN IsInterfaceBroadcast(PIP_INTERFACE Interface, PIP_ADDRESS Address)
{
    return Address->Address.IPv4Address == MAXULONG;
}

BOOLEAN IsInterfaceOnLink(PIP_INTERFACE Interface, PIP_ADDRESS Address)
{
    return FALSE;
}

PIP_INTERFACE FindOnLinkInterface(PIP_ADDRESS Address) { return NULL; }
PIP_INTERFACE IPLocateInterfaceByIndex(ULONG Index)
{
    for (UINT i = 0; i < RTL_NUMBER_OF(Links); ++i)
        if (Links[i].Index == Index && ReadBooleanAcquire(&Links[i].Registered) && IPReferenceInterface(&Links[i]))
            return &Links[i];
    return NULL;
}
VOID TiSignalChange(VOID) { Changes++; }
VOID PathConfirm(PIP_INTERFACE Interface, ULONG Destination) { Unexpected++; }
VOID PathUnreachable(PIP_INTERFACE Interface, ULONG NextHop) { Unexpected++; }

BOOLEAN ARPTransmit(PIP_ADDRESS Address, PVOID HardwareAddress, PIP_INTERFACE Interface)
{
    if (Address->Address.IPv4Address == DH2N(0xc0000251))
    {
        ++Probes;
        return TRUE;
    }
    Unexpected++;
    return FALSE;
}

static VOID
CheckSelection(PIP_ADDRESS Target, PIP_ADDRESS Gateways, PIP_INTERFACE Ingress, INT Expected, BOOLEAN Remember)
{
    UINT Counts[2] = {0};
    UINT Different = 0, Invalid = 0;

    for (UINT i = 0; i < RTL_NUMBER_OF(Placement); ++i)
    {
        ULONG Flow = RouteFlowKey(0, IPPROTO_TCP, WH2N((USHORT)(i + 1)), WH2N(443));
        PNEIGHBOR_CACHE_ENTRY Hop = Ingress ? RouteForwardIPv4(Target, Ingress, Flow) : RouteIPv4(Target, NULL, Flow);

        if (Hop)
        {
            UINT Index = Hop->Interface == &Links[0] ? 0 : 1;

            if (Hop->Interface != &Links[Index] || !AddrIsEqual(&Hop->Address, &Gateways[Index]))
                Invalid++;
            else
                Counts[Index]++;
            if (Remember)
                Placement[i] = (UCHAR)Index;
            else if (Expected < 0 && Placement[i] != Index)
                Different++;
            NBDereferenceNeighbor(Hop);
        }
        else
            Invalid++;
    }
    ok(!Invalid, "%u missing or incorrect next hops\n", Invalid);
    ok(!Different, "%u flows changed after reinstalling equal routes\n", Different);
    if (Expected >= 0)
    {
        ok(Counts[Expected] == RTL_NUMBER_OF(Placement), "%u flows on expected link %d\n", Counts[Expected], Expected);
    }
    else
    {
        trace("ECMP split %u %u\n", Counts[0], Counts[1]);
        ok(Counts[0] && Counts[1], "All flows selected one gateway\n");
    }
}

VOID CheckMembership(PIP_INTERFACE Links, PIP_NTE Addresses);

static VOID
CheckMulticast(VOID)
{
    IP_NTE Addresses[2] = {0};
    PIP_INTERFACE Selected;
    KIRQL Irql;

    InitializeListHead(&InterfaceListHead);
    InitializeListHead(&NetTableListHead);
    KeInitializeSpinLock(&InterfaceListLock);
    KeInitializeSpinLock(&NetTableListLock);
    for (UINT i = 0; i < RTL_NUMBER_OF(Links); ++i)
    {
        InsertTailList(&InterfaceListHead, &Links[i].ListEntry);
        Links[i].ManualMetric = TRUE;
        Links[i].InterfaceMetric = 10 + i;
        Addresses[i].Interface = &Links[i];
        Addresses[i].Unicast = Links[i].Unicast;
        Addresses[i].DadState = i ? IpDadStatePreferred : IpDadStateTentative;
        InsertTailList(&NetTableListHead, &Addresses[i].ListEntry);
    }
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    Selected = GetMulticastInterface(0);
    KeLowerIrql(Irql);
    ok(Selected == &Links[1], "Selected a tentative IPv4 source\n");
    if (Selected)
        IPDereferenceInterface(Selected);
    Selected = GetDefaultInterface();
    ok(Selected == &Links[0], "Broadcast selection must work during DHCP\n");
    if (Selected)
        IPDereferenceInterface(Selected);
    CheckMembership(Links, Addresses);
    Addresses[0].DadState = IpDadStatePreferred;
    Selected = GetMulticastInterface(0);
    ok(Selected == &Links[0], "Lower metric ignored after address assignment\n");
    if (Selected)
        IPDereferenceInterface(Selected);
    Selected = GetMulticastInterface(DH2N(Links[1].Index));
    ok(Selected == &Links[1], "Explicit interface ignored\n");
    if (Selected)
        IPDereferenceInterface(Selected);
    Selected = GetMulticastInterface(Links[1].Unicast.Address.IPv4Address);
    ok(Selected == &Links[1], "Explicit IPv4 address ignored\n");
    if (Selected)
        IPDereferenceInterface(Selected);
    Addresses[0].DadState = Addresses[1].DadState = IpDadStateTentative;
    Selected = GetMulticastInterface(0);
    ok(!Selected, "Selected multicast without a usable source\n");
    if (Selected)
        IPDereferenceInterface(Selected);
    for (UINT i = 0; i < RTL_NUMBER_OF(Links); ++i)
    {
        Links[i].ManualMetric = FALSE;
        RemoveEntryList(&Links[i].ListEntry);
        RemoveEntryList(&Addresses[i].ListEntry);
    }
    ok(!References, "Multicast selection leaked %ld references\n", References);
}

static VOID
CheckRoutes(VOID)
{
    IP_ADDRESS Zero = {0}, Target = {0}, Gateways[2] = {0};
    PNEIGHBOR_CACHE_ENTRY Held;
    NTSTATUS Status;
    KIRQL Irql;

    AddrInitIPv4(&Zero, 0);
    AddrInitIPv4(&Target, DH2N(0xcb007109));
    for (UINT i = 0; i < RTL_NUMBER_OF(Links); ++i)
    {
        AddrInitIPv4(&Gateways[i], DH2N(i ? 0x0ad51c27 : 0x0a000001));
        Status = RouterCreateRoute(&Zero, &Zero, &Gateways[i], &Links[i], 1);
        ok(Status == STATUS_SUCCESS, "Create gateway returned %08lx\n", Status);
        if (!NT_SUCCESS(Status))
            return;
        Status = RouterCreateRoute(&Zero, &Zero, &Gateways[i], &Links[i], 1);
        ok(Status == STATUS_DUPLICATE_OBJECTID, "Duplicate gateway returned %08lx\n", Status);
    }
    ok(CountFIBs(NULL) == 2, "Two distinct routes expected\n");
    ok(Changes == 2, "Expected two routing notifications, got %u\n", Changes);
    CheckSelection(&Target, Gateways, NULL, -1, TRUE);
    CheckSelection(&Target, Gateways, &Links[0], 1, FALSE);
    CheckSelection(&Target, Gateways, &Links[1], 0, FALSE);
    for (UINT i = 0; i < RTL_NUMBER_OF(Links); ++i)
    {
        KeRaiseIrql(DISPATCH_LEVEL, &Irql);
        Held = RouteIPv4(&Links[1 - i].Unicast, &Links[i], 0);
        KeLowerIrql(Irql);
        ok(Held && Held->Interface == &Links[i] && AddrIsEqual(&Held->Address, &Gateways[i]),
           "Local destination bypassed interface %lu\n", Links[i].Index);
        if (Held)
            NBDereferenceNeighbor(Held);
    }
    Status = RouterSetRouteMetricV4(&Links[1], 0, 0, Gateways[1].Address.IPv4Address, 2);
    ok(Status == STATUS_SUCCESS, "Change route metric returned %08lx\n", Status);
    CheckSelection(&Target, Gateways, NULL, 0, FALSE);
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    Held = RouteTransportIPv4(&Target, Links[1].Unicast.Address.IPv4Address, IPPROTO_TCP, WH2N(80), WH2N(443));
    KeLowerIrql(Irql);
    ok(Held && Held->Interface == &Links[1], "Bound source did not constrain the route\n");
    Status = RouterRemoveRoute(&Links[1], &Zero, &Zero, &Gateways[1]);
    ok(Status == STATUS_SUCCESS, "Remove gateway returned %08lx\n", Status);
    NBDestroyNeighborsForInterface(&Links[1]);
    if (Held)
    {
        ok(Held->Removed && AddrIsEqual(&Held->Address, &Gateways[1]), "Pinned gateway lost on removal\n");
        NBDereferenceNeighbor(Held);
    }
    ok(References == 1, "One interface reference expected, got %ld\n", References);
    CheckSelection(&Target, Gateways, NULL, 0, FALSE);
    RouterRemoveRoutesForInterface(&Links[0]);
    ok(!CountFIBs(NULL), "Removed routes still present\n");
    for (UINT i = RTL_NUMBER_OF(Links); i; --i)
    {
        Status = RouterCreateRoute(&Zero, &Zero, &Gateways[i - 1], &Links[i - 1], 1);
        ok(Status == STATUS_SUCCESS, "Reinstall gateway returned %08lx\n", Status);
    }
    CheckSelection(&Target, Gateways, NULL, -1, FALSE);
}

KMT_MESSAGE_HANDLER TestEcmp;

static TDIEntityInfo Providers[6];
TDIEntityInfo *EntityList = Providers;
ULONG EntityCount, EntityMax = RTL_NUMBER_OF(Providers);
KSPIN_LOCK EntityListLock;

static VOID
CheckProviders(VOID)
{
    TDIEntityID Id = {IF_ENTITY, 0};
    PIP_INTERFACE Interface;
    IPARP_ENTRY Row = {0}, Result = {0};
    IP_ADDRESS Destination;
    NTSTATUS Status;
    PNEIGHBOR_CACHE_ENTRY Neighbor;
    UCHAR Learned[6] = {2, 0, 0, 0, 0, 3};
    ULONG Count;

    KeInitializeSpinLock(&EntityListLock);
    WriteBooleanRelease(&Links[0].Registered, FALSE);
    InsertTDIInterfaceEntity(Links);
    Interface = InetReferenceLink(Id);
    ok(!Interface, "unpublished interface became visible\n");
    if (Interface)
        IPDereferenceInterface(Interface);
    WriteBooleanRelease(&Links[0].Registered, TRUE);
    Interface = InetReferenceLink(Id);
    ok(Interface == Links, "missing registered link\n");
    RemoveTDIInterfaceEntity(Links);
    ok(!EntityCount, "provider count %lu\n", EntityCount);
    if (Interface)
        IPDereferenceInterface(Interface);

    Row.Index = Links[0].Index;
    Row.LogAddr = DH2N(0xc0000250);
    Row.AddrSize = sizeof(Learned);
    Row.PhysAddr[0] = 2;
    Row.PhysAddr[5] = 1;
    Row.Type = ARP_ENTRY_STATIC;
    Status = InfoTdiSetArptableMIB(Links, &Row, sizeof(Row));
    ok(NT_SUCCESS(Status), "add neighbor %08lx\n", Status);
    Row.PhysAddr[5] = 2;
    Status = InfoTdiSetArptableMIB(Links, &Row, sizeof(Row));
    ok(NT_SUCCESS(Status), "update neighbor %08lx\n", Status);
    AddrInitIPv4(&Destination, Row.LogAddr);
    Neighbor = NBLocateNeighbor(&Destination, Links);
    ok(Neighbor != NULL, "neighbor missing\n");
    if (Neighbor)
    {
        NBUpdateNeighbor(Neighbor, Learned, 0);
        NBDereferenceNeighbor(Neighbor);
    }
    Count = NBCopyNeighbors(Links, &Result, 1);
    ok(Count == 1 && Result.Type == ARP_ENTRY_STATIC && RtlEqualMemory(Result.PhysAddr, Row.PhysAddr, Row.AddrSize),
       "expected updated static neighbor, got %lu rows, type %lu, last byte %u\n", Count, Result.Type, Result.PhysAddr[5]);
    Row.Type = ARP_ENTRY_INVALID;
    Status = InfoTdiSetArptableMIB(Links, &Row, sizeof(Row));
    ok(NT_SUCCESS(Status) && !NBCopyNeighbors(Links, NULL, 0), "remove neighbor %08lx\n", Status);
}

static NTSTATUS NTAPI
ResolutionComplete(PDEVICE_OBJECT Device, PIRP Irp, PVOID Context)
{
    ULONG *Count = Context;

    ++*Count;
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static VOID
CheckResolution(PDEVICE_OBJECT Device)
{
    IP_ADDRESS Destination;
    UCHAR Mac[6] = {2, 0, 0, 0, 0, 9};
    ULONG i;

    AddrInitIPv4(&Destination, DH2N(0xc0000251));
    for (i = 0; i != 3; ++i)
    {
        PNEIGHBOR_CACHE_ENTRY Neighbor = NBFindOrCreateNeighbor(Links, &Destination);
        PIRP Irp = IoAllocateIrp(2, FALSE);
        UCHAR Result[sizeof(Mac)] = {0};
        PIO_STACK_LOCATION Stack;
        ULONG Completed = 0;
        NTSTATUS Status;

        ok(Irp && Neighbor, "could not prepare resolution\n");
        if (!Neighbor || !Irp)
        {
            if (Irp)
                IoFreeIrp(Irp);
            if (Neighbor)
            {
                NBRemoveNeighbor(Neighbor);
                NBDereferenceNeighbor(Neighbor);
            }
            return;
        }
        IoSetNextIrpStackLocation(Irp);
        IoGetCurrentIrpStackLocation(Irp)->DeviceObject = Device;
        IoSetCompletionRoutine(Irp, ResolutionComplete, &Completed, TRUE, TRUE, TRUE);
        IoSetNextIrpStackLocation(Irp);
        Stack = IoGetCurrentIrpStackLocation(Irp);
        Stack->DeviceObject = Device;
        Stack->Parameters.DeviceIoControl.OutputBufferLength = sizeof(Result);
        Irp->AssociatedIrp.SystemBuffer = Result;
        Irp->Tail.Overlay.DriverContext[0] = &Completed;
        Probes = 0;
        Status = NBResolveAddress(Neighbor, Irp);
        ok(Status == STATUS_PENDING && !Completed && Probes == 1, "resolve %08lx completions %lu probes %lu\n", Status, Completed, Probes);
        if (i == 1 && Status == STATUS_PENDING)
        {
            BOOLEAN Cancelled = IoCancelIrp(Irp);

            ok(Cancelled && Completed == 1, "cancel %u completions %lu\n", Cancelled, Completed);
            ok(!Neighbor->Pending && IsListEmpty(&Neighbor->Queue), "cancel left %lu pending neighbors\n", Neighbor->Pending);
            Neighbor->Deadline = 0;
            NBFastTimeout();
            ok(Neighbor->Removed && !Unexpected, "idle probe expiry raised %u path errors\n", Unexpected);
        }
        if (i != 2)
            NBUpdateNeighbor(Neighbor, Mac, 0);
        NBRemoveNeighbor(Neighbor);
        NBDereferenceNeighbor(Neighbor);
        ok(Completed == 1 && Irp->Tail.Overlay.DriverContext[0] == &Completed, "completion count %lu\n", Completed);
        Status = i == 0 ? STATUS_SUCCESS : i == 1 ? STATUS_CANCELLED : STATUS_HOST_UNREACHABLE;
        ok(Irp->IoStatus.Status == Status, "resolution %lu returned %08lx\n", i, Irp->IoStatus.Status);
        ok(Irp->IoStatus.Information == (i ? 0 : sizeof(Mac)), "resolution %lu size %Iu\n", i, Irp->IoStatus.Information);
        ok(i ? !Result[0] : RtlEqualMemory(Result, Mac, sizeof(Mac)), "resolution %lu returned wrong bytes\n", i);
        IoFreeIrp(Irp);
    }
}

NTSTATUS
TestEcmp(PDEVICE_OBJECT DeviceObject, ULONG ControlCode, PVOID Buffer, SIZE_T InLength, PSIZE_T OutLength)
{
    NTSTATUS Status;
    LONG Previous;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Previous = InterlockedCompareExchange(&Active, 1, 0);
    if (Previous)
        return STATUS_DEVICE_BUSY;
    ASSERT(!Previous);
    Changes = Unexpected = 0;
    RtlZeroMemory(Links, sizeof(Links));
    for (UINT i = 0; i < RTL_NUMBER_OF(Links); ++i)
    {
        ExInitializeRundownProtection(&Links[i].Rundown);
        Links[i].Index = i ? 106 : 2;
        Links[i].AddressLength = 6;
        Links[i].Forwarding = TRUE;
        AddrInitIPv4(&Links[i].Unicast, DH2N(0xc0000201 + i));
        WriteBooleanRelease(&Links[i].Registered, TRUE);
    }
    NBStartup();
    CheckProviders();
    CheckResolution(DeviceObject);
    CheckMulticast();
    Status = RouterStartup();
    ok(Status == STATUS_SUCCESS, "Start route table returned %08lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        CheckRoutes();
        Status = RouterShutdown();
        ok(Status == STATUS_SUCCESS, "Stop route table returned %08lx\n", Status);
    }
    NBShutdown();
    ok(!References, "%ld interface references remain\n", References);
    ok(!Unexpected, "%u unexpected callbacks\n", Unexpected);
    for (UINT i = 0; i < RTL_NUMBER_OF(Links); ++i)
    {
        WriteBooleanRelease(&Links[i].Registered, FALSE);
        if (!References)
            ExWaitForRundownProtectionRelease(&Links[i].Rundown);
    }
    Previous = InterlockedExchange(&Active, 0);
    ASSERT(Previous == 1);
    return STATUS_SUCCESS;
}
