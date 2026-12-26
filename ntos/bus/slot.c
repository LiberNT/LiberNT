/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Slots the firmware looks after: devices it announces, and those it lets go
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include "event.h"

/* What the firmware says about the slot of a PCI function */
VOID
LbpReadSlot(PBUS_DEVICE Device)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;

    PAGED_CODE();
    ASSERT(Device->Pci && !Device->Fdo);
    LbpAcquireAml();
    if (Device->Node)
    {
        LbpOpenContext(&Context, &Heap);
        Device->Ejectable = AmlChild(Device->Node, "_EJ0") != NULL;
        Device->Removable = Device->Ejectable || (LbpInteger(&Context, Device->Node, "_RMV", 0) & 1);
        Device->SlotName = (ULONG)LbpInteger(&Context, Device->Node, "_SUN", MAXULONG);
        LbpFreeHeap(&Heap);
    }
    LbpReleaseAml();
}

static BOOLEAN
LbpHasPciBus(PBUS_DEVICE Device)
{
    if (Device->Fdo || Device->Absent)
        return FALSE;
    return Device->Pci ? PCI_CONFIGURATION_TYPE(&Device->PciConfig) == PCI_BRIDGE_TYPE : LbpPciRoot(Device);
}

/* The namespace itself is scanned by LbpRequestCheck; this is for the functions, which only their bus can find */
VOID
LbpNotifySlot(AML_NODE *Node, ULONGLONG Code)
{
    PBUS_DEVICE Device;

    ASSERT(LbpAmlOwned());
    if (Code == AML_NOTIFY_EJECT_REQUEST)
    {
        Device = LbpController(Node);
        if (Device && !Device->Fdo && Device->Ejectable && !Device->Absent && !Device->Missing)
            IoRequestDeviceEject(Device->Self);
        return;
    }
    if (Code != AML_NOTIFY_BUS_CHECK && Code != AML_NOTIFY_DEVICE_CHECK)
        return;
    /* A device check names the device that came or went, a bus check the bus it is on or one above */
    if (Code == AML_NOTIFY_DEVICE_CHECK)
        Node = Node->Parent;
    for (; Node; Node = Node->Parent)
    {
        Device = LbpController(Node);
        if (Device && LbpHasPciBus(Device))
        {
            IoInvalidateDeviceRelations(Device->Self, BusRelations);
            return;
        }
    }
}

/* The drivers have let go of the device; _EJ0 takes it off the bus */
NTSTATUS
LbpEject(PBUS_DEVICE Device)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_VALUE Input = {0}, Result;
    AML_NODE *Method;
    BOOLEAN Done = FALSE;
    USHORT Vendor;

    PAGED_CODE();
    ASSERT(!Device->Fdo && Device->Ejectable && !Device->Started);
    LbpAcquireAml();
    Method = Device->Node ? AmlChild(Device->Node, "_EJ0") : NULL;
    if (Method)
    {
        Input.Kind = AmlInteger;
        Input.Number = 1;
        LbpOpenContext(&Context, &Heap);
        Context.EventDevice = Device->Parent;
        Done = AmlEvaluate(&Context, Method, &Input, 1, &Result) && !(LbpInteger(&Context, Device->Node, "_STA", 0) & 1);
        LbpFreeHeap(&Heap);
    }
    if (!Device->Pci)
        LbpRequestCheck(Device->Parent);
    LbpReleaseAml();
    if (Device->Pci)
    {
        if (LbpConfig(Device, 0, &Vendor, sizeof(Vendor), FALSE) && Vendor == Device->PciConfig.VendorID)
            Done = FALSE;
        IoInvalidateDeviceRelations(Device->Parent->Physical, BusRelations);
    }
    if (!Done)
        DPRINT1("ACPI: the firmware did not let go of device %p\n", Device->Self);
    return Done ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}
