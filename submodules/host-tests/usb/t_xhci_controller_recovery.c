/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that devices can be enumerated again after a controller reset, which disables every slot
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbxhci/usbxhci.h"
static VOID WriteRegister(PULONG Register, ULONG Value);
#undef WRITE_REGISTER_ULONG
#define WRITE_REGISTER_ULONG(Register, Value) WriteRegister((PULONG)(Register), (Value))
#include "drivers/usb/usbxhci/usbxhci.c"
#include <hostrt.h>

#define DISK 1
#define MOUSE 2
#define DISK_PORT 3
#define MOUSE_PORT 4

static XHCI_EXTENSION Extension;
static XHCI_TRB CommandRing[XHCI_COMMAND_RING_TRBS];
static XHCI_TRB EventRing[XHCI_EVENT_RING_TRBS];
static XHCI_ERST_ENTRY Erst[XHCI_ERST_MAX_ENTRIES];
static ULONGLONG Dcbaa[XHCI_MAX_SLOTS + 1], Scratchpads[1];
static volatile LONG Tickets[1];
static struct { BOOLEAN Hung, Enabled[4]; ULONG Command, CommandCycle, Event, EventCycle, Resets; } Controller;

ULONG NTAPI KeGetCurrentProcessorNumberEx(PPROCESSOR_NUMBER Number)
{
    return 0;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Timeout != NULL);
    return ((PDISPATCHER_HEADER)Object)->SignalState ? STATUS_SUCCESS : STATUS_TIMEOUT;
}

static VOID RunCommands(VOID)
{
    while ((CommandRing[Controller.Command].Control & XHCI_TRB_CYCLE) == Controller.CommandCycle)
    {
        PXHCI_TRB Command = &CommandRing[Controller.Command];
        PXHCI_TRB Event = &EventRing[Controller.Event++];
        ULONG Type = (Command->Control & XHCI_TRB_TYPE_MASK) >> XHCI_TRB_TYPE_SHIFT;
        ULONG Slot = Command->Control >> 24, Code = XHCI_COMPLETION_SUCCESS;
        ULONGLONG Pointer = Extension.CommandRingPhysical.QuadPart + Controller.Command++ * sizeof(XHCI_TRB);

        if (Type == XHCI_TRB_TYPE_ENABLE_SLOT)
        {
            for (Slot = 1; Controller.Enabled[Slot]; Slot++);
            Controller.Enabled[Slot] = TRUE;
        }
        else if (!Controller.Enabled[Slot])
        {
            Code = XHCI_COMPLETION_SLOT_NOT_ENABLED;
        }
        Event->Parameter1 = (ULONG)Pointer;
        Event->Parameter2 = (ULONG)(Pointer >> 32);
        Event->Status = Code << 24;
        Event->Control = (Slot << 24) | (XHCI_TRB_TYPE_COMMAND_COMPLETION << XHCI_TRB_TYPE_SHIFT) | Controller.EventCycle;
    }
}

/* xHCI 4.2: a host controller reset disables all device slots and stops both rings */
static VOID WriteRegister(PULONG Register, ULONG Value)
{
    PXHCI_OPERATIONAL_REGISTERS Operational = (PVOID)Extension.OperationalRegisters;

    *Register = Value;
    if (Register == (PULONG)&Operational->UsbCmd)
    {
        if (Value & XHCI_USBCMD_HCRST)
        {
            RtlZeroMemory(&Controller.Enabled, sizeof(Controller.Enabled));
            Controller.Hung = FALSE;
            Controller.Command = Controller.Event = 0;
            Controller.CommandCycle = Controller.EventCycle = 1;
            Controller.Resets++;
            *Register = 0;
        }
        Operational->UsbSts = (*Register & XHCI_USBCMD_RS) ? 0 : XHCI_USBSTS_HCH;
    }
    else if (Register == (PULONG)&Operational->UsbSts)
    {
        *Register = (Operational->UsbCmd & XHCI_USBCMD_RS) ? 0 : XHCI_USBSTS_HCH;
    }
    else if (Register == (PULONG)Extension.DoorbellArray && !Controller.Hung)
    {
        RunCommands();
    }
}

static VOID Attach(UCHAR Id, UCHAR Port, UCHAR Address)
{
    PXHCI_DEVICE_SLOT Slot = &Extension.DeviceSlots[Id];

    Controller.Enabled[Id] = TRUE;
    Slot->SlotId = Id;
    Slot->InUse = Slot->Addressed = Slot->Configured = TRUE;
    Slot->RootPortNumber = Slot->PortNumber = Port;
    XHCI_UpdateDeviceAddressMap(&Extension, Slot, Address);
}

int main(void)
{
    UCHAR SlotId = 0;

    Extension.OperationalRegisters = calloc(1, 0x1000);
    Extension.RuntimeRegisters = calloc(1, 0x1000);
    Extension.DoorbellArray = calloc(256, sizeof(ULONG));
    Extension.OperationalRegisters->PageSize = XHCI_PAGE_SIZE_4K;
    Extension.OperationalRegisters->UsbCmd = XHCI_USBCMD_RS;
    Extension.MaxSlots = 3;
    Extension.NumberOfPorts = 4;
    Extension.HciVersion = 0x96;
    Extension.Supports64Bit = TRUE;
    Extension.CommandRing = CommandRing;
    Extension.CommandRingPhysical.QuadPart = 0x10000;
    Extension.CommandRingTrbCount = XHCI_COMMAND_RING_TRBS;
    Extension.CommandRingCycleState = 1;
    Extension.EventRing = EventRing;
    Extension.EventRingPhysical.QuadPart = 0x20000;
    Extension.EventRingCycleState = 1;
    Extension.ErstTable = Erst;
    Extension.ErstTablePhysical.QuadPart = 0x30000;
    XHCI_ChooseEventRingSize(&Extension, 1 << 4);
    Extension.Dcbaa = Dcbaa;
    Extension.DcbaaPhysical.QuadPart = 0x40000;
    Extension.ScratchpadPointerArray = Scratchpads;
    Extension.EventTicketOnCpu = Tickets;
    Extension.EventTicketCpuCount = RTL_NUMBER_OF(Tickets);
    Extension.ControllerRunning = TRUE;
    InitializeListHead(&Extension.DeferredTransferList);
    InitializeListHead(&Extension.CommandContextList);
    Attach(DISK, DISK_PORT, 1);
    Attach(MOUSE, MOUSE_PORT, 2);

    Controller.Hung = TRUE;
    Extension.DeviceSlots[DISK].PortResetSinceAddress = TRUE;
    HOST_CHECK(XHCI_MpResetDevice(&Extension, DISK_PORT) == MP_STATUS_SUCCESS);
    HOST_CHECK(Controller.Resets != 0);
    HOST_CHECK(!Extension.FatalError && Extension.ControllerRunning);
    HOST_CHECK(XHCI_FindSlotByPort(&Extension, DISK_PORT) == NULL);
    HOST_CHECK(XHCI_FindSlotByPort(&Extension, MOUSE_PORT) == NULL);
    HOST_CHECK(XHCI_FindSlotByAddress(&Extension, 1) == NULL);
    HOST_CHECK(XHCI_FindSlotByAddress(&Extension, 2) == NULL);

    HOST_CHECK(XHCI_MpResetDevice(&Extension, DISK_PORT) == MP_STATUS_SUCCESS);
    HOST_CHECK(XHCI_MpResetDevice(&Extension, MOUSE_PORT) == MP_STATUS_SUCCESS);
    HOST_CHECK(XHCI_SendCommand(&Extension, XHCI_TRB_TYPE_ENABLE_SLOT, 0, 0, 0, XHCI_COMMAND_TIMEOUT_MS, TRUE, &SlotId,
                                NULL) == MP_STATUS_SUCCESS);
    HOST_CHECK(SlotId == 1);
    return HOST_CHECK_DONE();
}
