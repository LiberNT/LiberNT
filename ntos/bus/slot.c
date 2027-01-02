/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Firmware and native PCI Express slot events and ejection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include "event.h"
#include "port.h"

#define SLOT_COMMAND_MS 1000
#define SLOT_POWER_OFF_MS 1000
#define SLOT_LINK_MS 1000
#define SLOT_POLL_MS 10
#define SLOT_SETTLE_MS 100
#define SLOT_BUTTON_MS 5000

static NTSTATUS LbpEjectSlot(PBUS_DEVICE Device);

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
    if (Device->Bridge && ReadAcquire(&Device->Bridge->NativeSlot))
    {
        Device->Removable = TRUE;
        Device->NativeEject = TRUE;
        Device->Ejectable = Device->Bridge->Messages.Slot.PowerControllerPresent;
    }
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
        if (Device && !Device->Fdo && Device->Ejectable && !Device->NativeEject && !Device->Absent && !Device->Missing)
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
            if (!ReadAcquire(&Device->NativeSlot))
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
    if (Device->NativeEject)
        return LbpEjectSlot(Device);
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
        KeWaitForSingleObject(&Device->Parent->Lock, Executive, KernelMode, FALSE, NULL);
        if (LbpConfig(Device, 0, &Vendor, sizeof(Vendor), FALSE) && Vendor == Device->PciConfig.VendorID)
            Done = FALSE;
        if (Done)
            Device->Absent = TRUE;
        KeReleaseMutex(&Device->Parent->Lock, FALSE);
        IoInvalidateDeviceRelations(Device->Parent->Physical, BusRelations);
    }
    if (!Done)
        DPRINT1("ACPI: the firmware did not let go of device %p\n", Device->Self);
    return Done ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

static BOOLEAN
LbpSlotStatus(BUS_PME_PORT *Port, PCI_EXPRESS_SLOT_STATUS_REGISTER *Status)
{
    PBUS_DEVICE Device = Port->Device;
    ULONG Offset = Device->Messages.Root + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, SlotStatus);

    ASSERT(KeGetCurrentIrql() == HIGH_LEVEL);
    return LbpConfig(Device, Offset, Status, sizeof(*Status), FALSE) && Status->AsUSHORT != MAXUSHORT;
}

static BOOLEAN
LbpAckSlot(BUS_PME_PORT *Port, PCI_EXPRESS_SLOT_STATUS_REGISTER Ack)
{
    PBUS_DEVICE Device = Port->Device;
    ULONG Offset = Device->Messages.Root + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, SlotStatus);

    ASSERT(KeGetCurrentIrql() == HIGH_LEVEL);
    ASSERT(Ack.AsUSHORT != 0);
    ASSERT(!Ack.PresenceDetectState);
    if (!LbpConfig(Device, Offset, &Ack, sizeof(Ack), TRUE))
        return FALSE;
    if (Ack.CommandCompleted)
        Port->Busy = FALSE;
    return TRUE;
}

BOOLEAN
LbpSlotInterrupt(BUS_PME_PORT *Port)
{
    BOOLEAN Handled = FALSE;
    ULONG I;

    ASSERT(Port->Caps.HotPlugCapable);
    for (I = 0; I < 32; ++I)
    {
        PCI_EXPRESS_SLOT_STATUS_REGISTER Status, Ack = {0};
        KIRQL Irql = LbpLockPme();

        if (!Port->Active || !LbpSlotStatus(Port, &Status))
        {
            LbpUnlockPme(Irql);
            break;
        }
        Ack.PresenceDetectChanged = Status.PresenceDetectChanged;
        Ack.DataLinkStateChanged = Status.DataLinkStateChanged && Port->ReportsLink;
        Ack.PowerFaultDetected = Status.PowerFaultDetected && Port->Caps.PowerControllerPresent;
        Ack.AttentionButtonPressed = Status.AttentionButtonPressed && Port->Caps.AttentionButtonPresent;
        Ack.CommandCompleted = Status.CommandCompleted && !Port->Caps.NoCommandCompletedSupport;
        if (!Ack.AsUSHORT || !LbpAckSlot(Port, Ack))
        {
            LbpUnlockPme(Irql);
            break;
        }
        Handled = TRUE;
        Port->Events.AttentionButtonPressed |= Ack.AttentionButtonPressed;
        Port->OddPress ^= Ack.AttentionButtonPressed;
        Port->Events.PresenceDetectChanged |= Ack.PresenceDetectChanged;
        Port->Events.DataLinkStateChanged |= Ack.DataLinkStateChanged;
        Port->Events.PowerFaultDetected |= Ack.PowerFaultDetected;
        if (Port->Events.AsUSHORT && !Port->Queued)
            KeInsertQueueDpc(&Port->Dpc, NULL, NULL);
        LbpUnlockPme(Irql);
    }
    return Handled;
}

static BOOLEAN
LbpCommandDone(BUS_PME_PORT *Port)
{
    PCI_EXPRESS_SLOT_STATUS_REGISTER Status, Ack = {0};

    ASSERT(KeGetCurrentIrql() == HIGH_LEVEL);
    if (!Port->Busy)
        return TRUE;
    if (!LbpSlotStatus(Port, &Status) || !Status.CommandCompleted)
        return FALSE;
    Ack.CommandCompleted = TRUE;
    return LbpAckSlot(Port, Ack);
}

static BOOLEAN
LbpIssueSlotCommand(BUS_PME_PORT *Port, BOOLEAN Enable, BOOLEAN On, BOOLEAN Blink, PBOOLEAN FinishIndicator)
{
    PBUS_DEVICE Device = Port->Device;
    ULONG Offset = Device->Messages.Root + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, SlotControl);
    PCI_EXPRESS_SLOT_CONTROL_REGISTER Control;
    KIRQL Irql;
    USHORT Old;
    ULONG Elapsed;
    BOOLEAN Done, PoweringOff = FALSE;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    Irql = LbpLockPme();
    if (!LbpCommandDone(Port) || !LbpConfig(Device, Offset, &Control, sizeof(Control), FALSE) || Control.AsUSHORT == MAXUSHORT)
    {
        LbpUnlockPme(Irql);
        return FALSE;
    }
    Old = Control.AsUSHORT;
    *FinishIndicator = FALSE;
    Control.HotPlugInterruptEnable = Enable;
    Control.AttentionButtonEnable = Enable && Port->Caps.AttentionButtonPresent;
    Control.PowerFaultDetectEnable = Enable && Port->Caps.PowerControllerPresent;
    Control.CommandCompletedEnable = Enable && !Port->Caps.NoCommandCompletedSupport;
    Control.DataLinkStateChangeEnable = Enable && Port->ReportsLink;
    Control.PresenceDetectEnable = Enable;
    Control.ElectromechanicalLockControl = 0;
    if (Enable)
    {
        if (Port->Caps.PowerControllerPresent)
        {
            PoweringOff = !On && Control.PowerControllerControl == PowerOn;
            Control.PowerControllerControl = On ? PowerOn : PowerOff;
        }
        if (Port->Caps.PowerIndicatorPresent)
        {
            if (PoweringOff)
                *FinishIndicator = TRUE;
            else
                Control.PowerIndicatorControl = Blink ? IndicatorBlink : On ? IndicatorOn : IndicatorOff;
        }
        if (Port->Caps.AttentionIndicatorPresent)
            Control.AttentionIndicatorControl = Port->Fault ? IndicatorOn : IndicatorOff;
    }
    if (Old != Control.AsUSHORT)
    {
        if (!LbpConfig(Device, Offset, &Control, sizeof(Control), TRUE))
        {
            LbpUnlockPme(Irql);
            return FALSE;
        }
        Port->Busy = !Port->Caps.NoCommandCompletedSupport;
    }
    Done = LbpCommandDone(Port);
    LbpUnlockPme(Irql);
    for (Elapsed = 0; !Done && Elapsed < SLOT_COMMAND_MS; Elapsed += SLOT_POLL_MS)
    {
        LbpWaitForFunction(SLOT_POLL_MS);
        Irql = LbpLockPme();
        Done = LbpCommandDone(Port);
        LbpUnlockPme(Irql);
    }
    /* PCIe 6.7.1.8 requires a second before indicator-off or another power-on. */
    if (PoweringOff && Elapsed < SLOT_POWER_OFF_MS)
        LbpWaitForFunction(SLOT_POWER_OFF_MS - Elapsed);
    if (!Done)
        DPRINT1("PCI: %02lx:%lx slot command did not complete\n", Device->BusNumber, Device->Address);
    return Done;
}

static BOOLEAN
LbpSlotCommand(BUS_PME_PORT *Port, BOOLEAN Enable, BOOLEAN On, BOOLEAN Blink)
{
    BOOLEAN FinishIndicator;

    if (!LbpIssueSlotCommand(Port, Enable, On, Blink, &FinishIndicator))
        return FALSE;
    if (!FinishIndicator)
        return TRUE;
    ASSERT(Enable);
    ASSERT(!On);
    return LbpIssueSlotCommand(Port, Enable, On, Blink, &FinishIndicator) && !FinishIndicator;
}

static BOOLEAN
LbpLinkStateIs(BUS_PME_PORT *Port, BOOLEAN Active)
{
    PBUS_DEVICE Device = Port->Device;
    ULONG Offset = Device->Messages.Root + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, LinkStatus);
    PCI_EXPRESS_LINK_STATUS_REGISTER Link;

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    return LbpConfig(Device, Offset, &Link, sizeof(Link), FALSE) && Link.AsUSHORT != MAXUSHORT && Link.DataLinkLayerActive == Active;
}

/* The presence pins of some slots are not wired, but a link only comes up with a device */
static BOOLEAN
LbpSlotOccupied(BUS_PME_PORT *Port, PCI_EXPRESS_SLOT_STATUS_REGISTER Status)
{
    return Status.PresenceDetectState || (Port->ReportsLink && LbpLinkStateIs(Port, TRUE));
}

static BOOLEAN
LbpWaitForLink(BUS_PME_PORT *Port)
{
    ULONG I;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Port->ReportsLink)
    {
        for (I = 0; !LbpLinkStateIs(Port, TRUE); ++I)
        {
            if (I == SLOT_LINK_MS / SLOT_POLL_MS)
                return FALSE;
            LbpWaitForFunction(SLOT_POLL_MS);
        }
    }
    else
        LbpWaitForFunction(SLOT_LINK_MS);
    LbpWaitForFunction(SLOT_SETTLE_MS);
    return !Port->ReportsLink || LbpLinkStateIs(Port, TRUE);
}

static VOID
LbpCancelButton(BUS_PME_PORT *Port)
{
    KIRQL Irql;

    ASSERT(Port->Device->Lock.OwnerThread == KeGetCurrentThread());
    KeCancelTimer(&Port->Timer);
    KeRemoveQueueDpc(&Port->ButtonDpc);
    Irql = LbpLockPme();
    Port->Button = FALSE;
    Port->Expired = FALSE;
    LbpUnlockPme(Irql);
}

VOID
LbpPowerSlot(BUS_PME_PORT *Port, BOOLEAN Enable)
{
    PBUS_DEVICE Device = Port->Device;
    PCI_EXPRESS_SLOT_STATUS_REGISTER Status;
    KIRQL Irql;
    BOOLEAN Initial, Present, Cold = FALSE;
    PCI_EXPRESS_SLOT_CONTROL_REGISTER Control;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    Irql = LbpLockPme();
    if (Enable == Port->Active)
    {
        LbpUnlockPme(Irql);
        return;
    }
    if (!Enable)
    {
        Port->Active = FALSE;
        LbpUnlockPme(Irql);
        LbpCancelButton(Port);
        if (!LbpSlotCommand(Port, FALSE, FALSE, FALSE))
            DPRINT1("PCI: %02lx:%lx cannot disable slot interrupts\n", Device->BusNumber, Device->Address);
        return;
    }
    if (!LbpSlotStatus(Port, &Status))
    {
        LbpUnlockPme(Irql);
        return;
    }
    Initial = !ReadAcquire(&Device->NativeSlot);
    Present = LbpSlotOccupied(Port, Status);
    if (Initial)
    {
        Port->Present = Present;
        Cold = Present && Port->Caps.PowerControllerPresent &&
               LbpConfig(Device, Device->Messages.Root + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, SlotControl), &Control, sizeof(Control), FALSE) &&
               Control.PowerControllerControl == PowerOff;
    }
    else if (Port->Present != Present)
        Port->Events.PresenceDetectChanged = TRUE;
    if (Status.CommandCompleted)
    {
        PCI_EXPRESS_SLOT_STATUS_REGISTER Ack = {0};

        Ack.CommandCompleted = TRUE;
        if (!LbpAckSlot(Port, Ack))
        {
            LbpUnlockPme(Irql);
            return;
        }
    }
    LbpUnlockPme(Irql);
    if (!LbpSlotCommand(Port, TRUE, Present && !Port->Ejected && !Port->Fault && !Status.PowerFaultDetected, FALSE))
    {
        BOOLEAN Enabled;

        Irql = LbpLockPme();
        Enabled = Port->Busy && LbpConfig(Device, Device->Messages.Root + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, SlotControl), &Control, sizeof(Control), FALSE) &&
                  Control.AsUSHORT != MAXUSHORT && Control.HotPlugInterruptEnable;
        LbpUnlockPme(Irql);
        if (!Enabled)
        {
            DPRINT1("PCI: %02lx:%lx cannot enable slot interrupts\n", Device->BusNumber, Device->Address);
            return;
        }
    }
    if (Initial)
        Device->SlotBlocked = !Present || Cold || Status.PowerFaultDetected;
    if (Cold && !Status.PowerFaultDetected && LbpWaitForLink(Port))
        Device->SlotBlocked = FALSE;
    WriteRelease(&Device->NativeSlot, TRUE);
    Irql = LbpLockPme();
    Port->Active = TRUE;
    if (Port->Events.AsUSHORT && !Port->Queued)
        KeInsertQueueDpc(&Port->Dpc, NULL, NULL);
    LbpUnlockPme(Irql);
    LbpSlotInterrupt(Port);
}

static VOID
LbpEmptySlot(PBUS_DEVICE Bus)
{
    PLIST_ENTRY Link, Next;

    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    for (Link = Bus->Children.Flink; Link != &Bus->Children; Link = Next)
    {
        PBUS_DEVICE Child = CONTAINING_RECORD(Link, BUS_DEVICE, Link);

        Next = Link->Flink;
        Child->Absent = TRUE;
        if (!Child->Reported)
            LbpDeleteChild(Child);
    }
}

static BOOLEAN
LbpEjectTargets(PBUS_DEVICE Bus, PBUS_DEVICE Ejected)
{
    PLIST_ENTRY Link;
    BOOLEAN Pending = FALSE;
    BOOLEAN Request;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Bus->Bridge->Lock.OwnerThread == KeGetCurrentThread());
    Request = !Ejected || Ejected->SlotEject == SlotEjectIdle;
    if (Ejected)
        Ejected->SlotEject = SlotEjectIdle;
    for (Link = Bus->Children.Flink; Link != &Bus->Children; Link = Link->Flink)
    {
        PBUS_DEVICE Child = CONTAINING_RECORD(Link, BUS_DEVICE, Link);

        if (Child == Ejected || !Child->Reported || Child->Missing || Child->Absent || !Child->Ejectable)
            continue;
        ASSERT(Child->NativeEject);
        if (!Request && Child->SlotEject == SlotEjectIdle)
        {
            BOOLEAN Started;

            KeWaitForSingleObject(&Child->Lock, Executive, KernelMode, FALSE, NULL);
            Started = Child->Started;
            KeReleaseMutex(&Child->Lock, FALSE);
            if (!Started)
                continue;
        }
        if (Request || Child->SlotEject == SlotEjectIdle)
            Child->SlotEject = SlotEjectRequested;
        Pending = TRUE;
    }
    return Pending;
}

static VOID
LbpRequestEjects(PBUS_DEVICE Bus)
{
    PDEVICE_OBJECT Target;
    PLIST_ENTRY Link;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    do
    {
        Target = NULL;
        KeWaitForSingleObject(&Bus->Lock, Executive, KernelMode, FALSE, NULL);
        for (Link = Bus->Children.Flink; !Bus->Missing && Link != &Bus->Children; Link = Link->Flink)
        {
            PBUS_DEVICE Child = CONTAINING_RECORD(Link, BUS_DEVICE, Link);

            if (Child->SlotEject != SlotEjectRequested || Child->Missing || Child->Absent)
                continue;
            ASSERT(Child->Reported && Child->Ejectable);
            Child->SlotEject = SlotEjectQueued;
            Target = Child->Self;
            ObReferenceObject(Target);
            break;
        }
        KeReleaseMutex(&Bus->Lock, FALSE);
        if (Target)
        {
            IoRequestDeviceEject(Target);
            ObDereferenceObject(Target);
        }
    } while (Target);
}

static NTSTATUS
LbpEjectSlot(PBUS_DEVICE Device)
{
    PBUS_DEVICE Bus = Device->Parent, Bridge = Device->Bridge;
    BUS_PME_PORT *Port;
    BOOLEAN Pending = FALSE;
    NTSTATUS Status = STATUS_NO_SUCH_DEVICE;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Bridge != NULL);
    KeWaitForSingleObject(&Bus->Lock, Executive, KernelMode, FALSE, NULL);
    KeWaitForSingleObject(&Bridge->Lock, Executive, KernelMode, FALSE, NULL);
    Port = Bridge->Pme;
    if (Port && Port->Active && !Device->Absent && !Device->Missing && !Bus->Missing)
    {
        LbpCancelButton(Port);
        Pending = LbpEjectTargets(Bus, Device);
        if (Pending)
            Status = STATUS_SUCCESS;
        else if (LbpSlotCommand(Port, TRUE, FALSE, FALSE))
        {
            Port->Ejected = TRUE;
            Bridge->SlotBlocked = TRUE;
            LbpEmptySlot(Bus);
            Status = STATUS_SUCCESS;
        }
        else
            Status = STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    KeReleaseMutex(&Bridge->Lock, FALSE);
    KeReleaseMutex(&Bus->Lock, FALSE);
    if (Pending)
        LbpRequestEjects(Bus);
    else if (NT_SUCCESS(Status))
        IoInvalidateDeviceRelations(Bus->Physical, BusRelations);
    return Status;
}

static BOOLEAN
LbpLinkLost(BUS_PME_PORT *Port, PBUS_DEVICE Bus)
{
    PLIST_ENTRY Link;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Bus->Bridge == Port->Device);
    ASSERT(Port->Device->Lock.OwnerThread == KeGetCurrentThread());
    if (Bus->QuietOwner || !LbpLinkStateIs(Port, FALSE))
        return FALSE;
    for (Link = Bus->Children.Flink; Link != &Bus->Children; Link = Link->Flink)
    {
        PBUS_DEVICE Child = CONTAINING_RECORD(Link, BUS_DEVICE, Link);
        BOOLEAN Lost;

        if (Child->Absent || Child->Missing)
            continue;
        KeWaitForSingleObject(&Child->Lock, Executive, KernelMode, FALSE, NULL);
        Lost = Child->PowerLost;
        KeReleaseMutex(&Child->Lock, FALSE);
        if (Lost)
            return FALSE;
    }
    /* A child may have finished resuming while we waited for its lock. */
    return LbpLinkStateIs(Port, FALSE);
}

static BOOLEAN
LbpServiceSlot(BUS_PME_PORT *Port, PBUS_DEVICE Bus, PBOOLEAN Eject)
{
    PBUS_DEVICE Device = Port->Device;
    PCI_EXPRESS_SLOT_STATUS_REGISTER Events, Status;
    BOOLEAN OddPress, Expired, Present, Changed, Online;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    Irql = LbpLockPme();
    Events = Port->Events;
    Port->Events.AsUSHORT = 0;
    OddPress = Port->OddPress;
    Port->OddPress = FALSE;
    Expired = Port->Expired;
    Port->Expired = FALSE;
    if (!LbpSlotStatus(Port, &Status))
    {
        LbpUnlockPme(Irql);
        return FALSE;
    }
    LbpUnlockPme(Irql);
    Present = LbpSlotOccupied(Port, Status);
    Changed = Events.PresenceDetectChanged || Present != Port->Present;
    if (Changed || Events.PowerFaultDetected ||
        (Events.DataLinkStateChanged && !Device->SlotBlocked && Port->ReportsLink && LbpLinkLost(Port, Bus)))
    {
        LbpCancelButton(Port);
        LbpEmptySlot(Bus);
        Device->SlotBlocked = TRUE;
        Port->Present = Present;
        if (Changed)
        {
            Port->Fault = FALSE;
            Port->Ejected = Events.AttentionButtonPressed && !OddPress;
        }
        if (Events.PowerFaultDetected)
            Port->Fault = TRUE;
        if (!Present || Port->Fault || !Changed)
        {
            LbpSlotCommand(Port, TRUE, FALSE, FALSE);
            return TRUE;
        }
    }
    Online = Present && !Device->SlotBlocked;
    if (Changed && Present && Port->Ejected)
        LbpSlotCommand(Port, TRUE, FALSE, FALSE);
    if (OddPress && !Port->Fault)
    {
        if (Port->Button)
        {
            LbpCancelButton(Port);
            Port->Ejected = !Online;
            LbpSlotCommand(Port, TRUE, Online, FALSE);
        }
        else if (LbpSlotCommand(Port, TRUE, Online, TRUE))
        {
            LARGE_INTEGER Due;

            Due.QuadPart = -10000LL * SLOT_BUTTON_MS;
            KeSetTimer(&Port->Timer, Due, &Port->ButtonDpc);
            Irql = LbpLockPme();
            Port->Button = TRUE;
            Port->Expired = KeReadStateTimer(&Port->Timer);
            LbpUnlockPme(Irql);
        }
    }
    else if (Expired && Port->Button)
    {
        LbpCancelButton(Port);
        if (Online || !Present)
            LbpSlotCommand(Port, TRUE, Online, FALSE);
        else
            Port->Ejected = FALSE;
        if (Online)
            *Eject = LbpEjectTargets(Bus, NULL);
    }
    if (Present && !Online && !Port->Button && !Port->Ejected && !Port->Fault &&
        (Changed || Expired || (Events.DataLinkStateChanged && Port->ReportsLink && LbpLinkStateIs(Port, TRUE))))
    {
        if (!LbpSlotCommand(Port, TRUE, TRUE, FALSE) || !LbpWaitForLink(Port))
            return !IsListEmpty(&Bus->Children);
        LbpSlotInterrupt(Port);
        Irql = LbpLockPme();
        if (!Port->Events.PresenceDetectChanged && !Port->Events.PowerFaultDetected &&
            LbpSlotStatus(Port, &Status) && LbpSlotOccupied(Port, Status) && !Status.PresenceDetectChanged && !Status.PowerFaultDetected)
            Device->SlotBlocked = FALSE;
        LbpUnlockPme(Irql);
        return !Device->SlotBlocked;
    }
    return Changed && !IsListEmpty(&Bus->Children);
}

static VOID NTAPI
LbpSlotWorker(PVOID Context)
{
    BUS_PME_PORT *Port = Context;
    PBUS_DEVICE Device = Port->Device;
    PBUS_DEVICE Bus = LbpReferenceSlotBus(Device);
    BOOLEAN Eject = FALSE, Invalidate = FALSE;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Bus)
        KeWaitForSingleObject(&Bus->Lock, Executive, KernelMode, FALSE, NULL);
    KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
    if (Device->Pme == Port && Port->Active && Bus && !Bus->Missing)
        Invalidate = LbpServiceSlot(Port, Bus, &Eject);
    Irql = LbpLockPme();
    ASSERT(Port->Queued);
    Port->Queued = FALSE;
    if (Bus && !Bus->Missing && Port->Active && (Port->Events.AsUSHORT || Port->Expired))
        KeInsertQueueDpc(&Port->Dpc, NULL, NULL);
    LbpUnlockPme(Irql);
    KeReleaseMutex(&Device->Lock, FALSE);
    if (Bus)
    {
        KeReleaseMutex(&Bus->Lock, FALSE);
        if (Invalidate)
            IoInvalidateDeviceRelations(Device->Self, BusRelations);
        if (Eject)
            LbpRequestEjects(Bus);
        IoReleaseRemoveLock(&Bus->RemoveLock, Device);
    }
    LbpReleasePort(Port);
}

VOID
LbpQueueSlot(BUS_PME_PORT *Port)
{
    KIRQL Irql;
    BOOLEAN Queue;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    Irql = LbpLockPme();
    Queue = Port->Active && !Port->Queued && (Port->Events.AsUSHORT || Port->Expired);
    if (Queue)
    {
        Port->Queued = TRUE;
        LbpReferencePort(Port);
    }
    LbpUnlockPme(Irql);
    if (Queue)
        ExQueueWorkItem(&Port->Work, DelayedWorkQueue);
}

static VOID NTAPI
LbpButtonExpired(PKDPC Dpc, PVOID Context, PVOID First, PVOID Second)
{
    BUS_PME_PORT *Port = Context;
    KIRQL Irql = LbpLockPme();

    ASSERT(Dpc == &Port->ButtonDpc);
    if (Port->Active && Port->Button && KeReadStateTimer(&Port->Timer))
        Port->Expired = TRUE;
    LbpUnlockPme(Irql);
    LbpQueueSlot(Port);
}

VOID
LbpInitializeSlot(BUS_PME_PORT *Port)
{
    PBUS_DEVICE Device = Port->Device;
    PCI_EXPRESS_LINK_CAPABILITIES_REGISTER Link;
    ULONG Offset = Device->Messages.Root + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, LinkCapabilities);

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Port->Caps.HotPlugCapable);
    Port->ReportsLink = LbpConfig(Device, Offset, &Link, sizeof(Link), FALSE) && Link.AsULONG != MAXULONG && Link.DataLinkLayerActiveReportingCapable;
    KeInitializeTimer(&Port->Timer);
    KeInitializeDpc(&Port->ButtonDpc, LbpButtonExpired, Port);
    ExInitializeWorkItem(&Port->Work, LbpSlotWorker, Port);
}
