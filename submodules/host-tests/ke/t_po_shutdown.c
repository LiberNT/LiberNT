/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Send S5 to the ACPI bus after the other power requests have completed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/pnpmgr/pnpnode.c"
#include "ntos/po/posystem.c"
#include "ntos/po/sleep.c"
#include <hostrt.h>

ERESOURCE IopDeviceTreeResource;
KSPIN_LOCK PopDopeGlobalLock;

static DEVICE_NODE RootNode, Hal, Peer, Bus, Child;
static DEVICE_OBJECT RootPdo, HalPdo, PeerPdo, BusPdo, Acpi, Filter, ChildPdo;
static POWER_ACTION Action;
static PIRP Pending;
static BOOLEAN PowerOffBus, AttachFilter;
static NTSTATUS PeerStatus, BusStatus;
static ULONG Children, Peers, Buses, Parents, Roots;

static NTSTATUS Notify(PDEVICE_OBJECT Device)
{
    if (Device == &ChildPdo)
        ++Children;
    else if (Device == &HalPdo)
        ++Parents;
    else if (Device == &RootPdo)
        ++Roots;
    else
    {
        HOST_CHECK(Device == IoGetAttachedDevice(&BusPdo));
        ++Buses;
        if (PowerOffBus && Action != PowerActionShutdownReset)
        {
            HOST_CHECK(Children == 1 && Parents == 1 && Roots == 1);
            HOST_CHECK(!Pending && Peers == 1);
            HOST_CHECK(!ExIsResourceAcquiredSharedLite(&IopDeviceTreeResource));
        }
        else
        {
            HOST_CHECK(Pending && !Parents && !Roots);
        }
        return BusStatus;
    }
    return STATUS_SUCCESS;
}

static VOID Finish(PDEVICE_OBJECT Device, PIRP Irp, NTSTATUS Status)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

    Irp->IoStatus.Status = Status;
    HOST_CHECK(Stack->CompletionRoutine(Device, Irp, Stack->Context) == STATUS_MORE_PROCESSING_REQUIRED);
}

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG MajorFunction,
                                        PDEVICE_OBJECT Device,
                                        PVOID Buffer,
                                        ULONG Length,
                                        PLARGE_INTEGER Offset,
                                        PKEVENT Event,
                                        PIO_STATUS_BLOCK Status)
{
    PIRP Irp = IoAllocateIrp(Device->StackSize, FALSE);

    if (Irp)
        Irp->UserEvent = Event;
    return Irp;
}

NTSTATUS NTAPI IofCallDriver(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    NTSTATUS Status;

    HOST_CHECK(Stack->MajorFunction == IRP_MJ_POWER && Stack->MinorFunction == IRP_MN_SET_POWER);
    HOST_CHECK(Stack->Parameters.Power.Type == SystemPowerState);
    HOST_CHECK(Stack->Parameters.Power.State.SystemState == PowerSystemShutdown);
    HOST_CHECK(Stack->Parameters.Power.ShutdownType == Action);
    if (Device == &PeerPdo)
    {
        HOST_CHECK(!Pending);
        Pending = Irp;
        return STATUS_PENDING;
    }
    Status = Notify(Device);
    if (Irp->UserEvent)
        IoFreeIrp(Irp);
    else
        Finish(Device, Irp, Status);
    return Status;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object,
                                     KWAIT_REASON Reason,
                                     KPROCESSOR_MODE Mode,
                                     BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    PIRP Irp = Pending;

    HOST_CHECK(Irp && Reason == Executive && Mode == KernelMode && !Alertable && !Timeout);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&IopDeviceTreeResource));
    if (!Irp)
        return STATUS_UNSUCCESSFUL;
    if (AttachFilter)
    {
        Acpi.AttachedDevice = &Filter;
        AttachFilter = FALSE;
    }
    Pending = NULL;
    ++Peers;
    Finish(&PeerPdo, Irp, PeerStatus);
    HOST_CHECK(KeReadStateEvent(Object));
    return STATUS_SUCCESS;
}

static VOID Shutdown(POWER_ACTION PowerAction, NTSTATUS PeerResult, NTSTATUS BusResult)
{
    LONG References = HostObjectReferences;
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    NTSTATUS Status;

    Action = PowerAction;
    PeerStatus = PeerResult;
    BusStatus = BusResult;
    Children = Peers = Buses = Parents = Roots = 0;
    Status = PopShutdownSendDevices(Action);
    HOST_CHECK(Status == (NT_SUCCESS(PeerStatus) ? BusStatus : PeerStatus));
    HOST_CHECK(Children == 1 && Peers == 1 && Buses == 1 && Parents == 1);
    HOST_CHECK(Roots == (Action != PowerActionShutdownReset));
    HOST_CHECK(!Pending && !ExIsResourceAcquiredSharedLite(&IopDeviceTreeResource));
    HOST_CHECK(HostObjectReferences == References);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
}

static VOID InitNode(PDEVICE_NODE Node, PDEVICE_OBJECT Device, PDEVICE_NODE Parent)
{
    Node->PhysicalDeviceObject = Device;
    Node->State = DeviceNodeStarted;
    Node->Parent = Parent;
    Node->Level = Parent ? Parent->Level + 1 : 0;
    Device->StackSize = 1;
}

int main(void)
{
    ExInitializeResourceLite(&IopDeviceTreeResource);
    IopRootDeviceNode = &RootNode;
    InitNode(&RootNode, &RootPdo, NULL);
    InitNode(&Hal, &HalPdo, &RootNode);
    InitNode(&Peer, &PeerPdo, &Hal);
    InitNode(&Bus, &BusPdo, &Hal);
    InitNode(&Child, &ChildPdo, &Bus);
    RootNode.Child = &Hal;
    Hal.Child = &Peer;
    Peer.Sibling = &Bus;
    Bus.Child = &Child;
    PowerOffBus = TRUE;
    RtlInitUnicodeString(&Bus.ServiceName, L"AcPi");
    BusPdo.DeviceType = FILE_DEVICE_BUS_EXTENDER;
    BusPdo.AttachedDevice = &Acpi;
    Acpi.StackSize = 2;
    Acpi.DeviceType = FILE_DEVICE_ACPI;
    Shutdown(PowerActionShutdownOff, STATUS_SUCCESS, STATUS_SUCCESS);
    Filter.StackSize = 3;
    AttachFilter = TRUE;
    Shutdown(PowerActionShutdown, STATUS_DEVICE_BUSY, STATUS_SUCCESS);
    Shutdown(PowerActionShutdownOff, STATUS_SUCCESS, STATUS_UNSUCCESSFUL);
    Shutdown(PowerActionShutdownOff, STATUS_DEVICE_BUSY, STATUS_UNSUCCESSFUL);
    Shutdown(PowerActionShutdownReset, STATUS_SUCCESS, STATUS_SUCCESS);
    Acpi.DeviceType = FILE_DEVICE_BUS_EXTENDER;
    Shutdown(PowerActionShutdownOff, STATUS_SUCCESS, STATUS_SUCCESS);
    PowerOffBus = FALSE;
    RtlInitUnicodeString(&Bus.ServiceName, L"acpitime");
    Shutdown(PowerActionShutdownOff, STATUS_SUCCESS, STATUS_SUCCESS);
    ExDeleteResourceLite(&IopDeviceTreeResource);
    return HOST_CHECK_DONE();
}
