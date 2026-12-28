/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check platform and PCI host bridge negotiations from IoAcpiOsc.asl
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <acpiioct.h>
#include <wdmguid.h>
#include <initguid.h>
#include <usbiodef.h>

#define OSC_SCOPES 15

#define NDEBUG
#include <debug.h>

typedef struct
{
    UCHAR Revision, Count, Length, Uuid;
    ULONG Flags, Support, Control;
} OSC_CALL;

typedef struct
{
    UCHAR Calls, Init, Resources, Phase;
    OSC_CALL Call[4];
} OSC_LOG;

static BOOLEAN
ReadLog(PDEVICE_OBJECT Device, OSC_LOG *Log, BOOLEAN Step)
{
    ACPI_EVAL_INPUT_BUFFER Input;
    UCHAR Buffer[FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument[0].Data) + OSC_SCOPES * sizeof(OSC_LOG)];
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Buffer;
    IO_STATUS_BLOCK IoStatus = {0};
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    RtlCopyMemory(Input.MethodName, Step ? "STEP" : "OSLG", 4);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_ACPI_EVAL_METHOD, Device, &Input, sizeof(Input), Buffer, sizeof(Buffer), FALSE, &Event, &IoStatus);
    if (!Irp)
        return FALSE;
    Status = IoCallDriver(Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (Status != STATUS_SUCCESS || IoStatus.Information < FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument[0].Data) + OSC_SCOPES * sizeof(*Log) ||
        Output->Signature != ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE || Output->Count != 1 ||
        Output->Argument[0].Type != ACPI_METHOD_ARGUMENT_BUFFER || Output->Argument[0].DataLength != OSC_SCOPES * sizeof(*Log))
        return FALSE;
    RtlCopyMemory(Log, Output->Argument[0].Data, OSC_SCOPES * sizeof(*Log));
    return TRUE;
}

static BOOLEAN
ReadPort(PDEVICE_OBJECT Device, PPCI_COMMON_CONFIG Config)
{
    IO_STATUS_BLOCK IoStatus = {0};
    PIO_STACK_LOCATION Stack;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Device, NULL, 0, NULL, &Event, &IoStatus);
    if (!Irp)
        return FALSE;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_READ_CONFIG;
    Stack->Parameters.ReadWriteConfig.WhichSpace = PCI_WHICHSPACE_CONFIG;
    Stack->Parameters.ReadWriteConfig.Buffer = Config;
    Stack->Parameters.ReadWriteConfig.Offset = 0;
    Stack->Parameters.ReadWriteConfig.Length = sizeof(*Config);
    Status = IoCallDriver(Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return NT_SUCCESS(Status) && IoStatus.Information == sizeof(*Config);
}

static BOOLEAN
CheckRootControl(UCHAR Mode, BOOLEAN Present)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\PCI");
    PDRIVER_OBJECT Driver;
    PDEVICE_OBJECT *List;
    PCI_COMMON_CONFIG Config = {0};
    ULONG Bus, Address, Count = 0, Size, I, J, At;
    NTSTATUS Status;
    BOOLEAN Seen = FALSE, Ready = FALSE;

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    if (skip(NT_SUCCESS(Status), "PCI driver status %lx\n", Status))
        return FALSE;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    Size = (Count + 16) * sizeof(*List);
    List = (PDEVICE_OBJECT *)ExAllocatePoolWithTag(NonPagedPool, Size, 'csOK');
    if (List)
    {
        Status = IoEnumerateDeviceObjectList(Driver, List, Size, &Count);
        for (I = 0; NT_SUCCESS(Status) && I < Count; ++I)
        {
            PDEVICE_OBJECT Device = List[I];
            ULONG Length;

            if ((Device->Flags & DO_BUS_ENUMERATED_DEVICE) &&
                NT_SUCCESS(IoGetDeviceProperty(Device, DevicePropertyBusNumber, sizeof(Bus), &Bus, &Length)) && !Bus &&
                NT_SUCCESS(IoGetDeviceProperty(Device, DevicePropertyAddress, sizeof(Address), &Address, &Length)) && Address == 0x140000 &&
                ReadPort(Device, &Config) && Config.VendorID == 0x1b36 && Config.DeviceID == 0xc)
            {
                Seen = TRUE;
                At = Config.u.type1.CapabilitiesPtr & ~3;
                for (J = 0; J < 48 && At >= PCI_COMMON_HDR_LENGTH; ++J)
                {
                    PCI_CAPABILITIES_HEADER *Header = (PVOID)((PUCHAR)&Config + At);

                    if (Header->CapabilityID == PCI_CAPABILITY_ID_PCI_EXPRESS)
                        break;
                    At = Header->Next & ~3;
                }
                if (J < 48 && At >= PCI_COMMON_HDR_LENGTH && At + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, RootStatus) <= sizeof(Config))
                {
                    PCI_EXPRESS_CAPABILITY *Port = (PVOID)((PUCHAR)&Config + At);

                    ok(Port->ExpressCapabilities.DeviceType == PciExpressRootPort, "Port type %u\n", Port->ExpressCapabilities.DeviceType);
                    /* QEMU's generic root port masks writes to PME Interrupt Enable. */
                    ok(!Port->RootControl.PMEInterruptEnable, "Root Control %x\n", Port->RootControl.AsUSHORT);
                    if (Mode)
                    {
                        static const DEVPROPKEY DeviceType = {{0x3ab22e31, 0x8264, 0x4b4e, {0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62}}, 1};
                        ULONG Kind = MAXULONG;
                        DEVPROPTYPE Type;

                        Status = IoGetDevicePropertyData(Device, &DeviceType, LOCALE_NEUTRAL, 0, sizeof(Kind), &Kind, &Length, &Type);
                        ok_eq_hex(Status, STATUS_SUCCESS);
                        if (NT_SUCCESS(Status))
                        {
                            ok_eq_ulong(Type, (DEVPROPTYPE)DEVPROP_TYPE_UINT32);
                            ok_eq_ulong(Length, (ULONG)sizeof(Kind));
                            ok_eq_ulong(Kind, Mode == 1 ? 8UL : 13UL);
                        }
                        ok(Port->ExpressCapabilities.SlotImplemented && Port->SlotCapabilities.HotPlugCapable, "Slot %lx\n", Port->SlotCapabilities.AsULONG);
                        ok(Port->SlotControl.HotPlugInterruptEnable == (Mode == 1), "Interrupt enable %x\n", Port->SlotControl.AsUSHORT);
                        ok(Port->SlotControl.PresenceDetectEnable == (Mode == 1), "Presence enable %x\n", Port->SlotControl.AsUSHORT);
                        Ready = Port->SlotControl.HotPlugInterruptEnable == (Mode == 1) && Port->SlotControl.PresenceDetectEnable == (Mode == 1);
                        if (Mode == 1)
                        {
                            ok(Port->SlotControl.AttentionButtonEnable, "Button enable %x\n", Port->SlotControl.AsUSHORT);
                            ok(Port->SlotControl.CommandCompletedEnable, "Completion enable %x\n", Port->SlotControl.AsUSHORT);
                            ok(Port->SlotStatus.PresenceDetectState == Present, "Presence %x\n", Port->SlotStatus.AsUSHORT);
                            if (Port->SlotCapabilities.PowerControllerPresent)
                                ok(Port->SlotControl.PowerControllerControl == !Present, "Power %x\n", Port->SlotControl.AsUSHORT);
                        }
                    }
                }
                else
                    ok(FALSE, "Missing PCIe capability at %lx\n", At);
            }
            ObDereferenceObject(Device);
        }
        ExFreePoolWithTag((PVOID)List, 'csOK');
    }
    ObDereferenceObject(Driver);
    if (Mode)
        ok(Seen, "No test port at 00:14.0\n");
    else
        skip(Seen, "Add pcie-root-port at 00:14.0\n");
    return Ready;
}

typedef struct
{
    KEVENT Changed;
    volatile LONG Arrivals, Removals;
} SLOT_TEST;

static NTSTATUS NTAPI
SlotChanged(PVOID Notification, PVOID Context)
{
    PDEVICE_INTERFACE_CHANGE_NOTIFICATION Change = Notification;
    SLOT_TEST *Test = Context;

    if (IsEqualGUID(&Change->Event, &GUID_DEVICE_INTERFACE_ARRIVAL))
        InterlockedIncrement(&Test->Arrivals);
    else if (IsEqualGUID(&Change->Event, &GUID_DEVICE_INTERFACE_REMOVAL))
        InterlockedIncrement(&Test->Removals);
    else
        return STATUS_SUCCESS;
    KeSetEvent(&Test->Changed, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

static VOID
CheckSlotEvents(PDEVICE_OBJECT Device, OSC_LOG *Log)
{
    SLOT_TEST Test = {0};
    PVOID Cookie;
    NTSTATUS Status;
    ULONG I, Steps = Log->Init;

    KeInitializeEvent(&Test.Changed, SynchronizationEvent, FALSE);
    Status = IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange, 0, (PVOID)&GUID_DEVINTERFACE_USB_HOST_CONTROLLER, KmtDriverObject, SlotChanged, &Test, &Cookie);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    for (I = 0; I < Steps; ++I)
    {
        LONG Arrivals, Removals;

        if (!ReadLog(Device, Log, TRUE))
        {
            ok(FALSE, "Cannot signal slot step %lu\n", I);
            break;
        }
        KeWaitForSingleObject(&Test.Changed, Executive, KernelMode, FALSE, NULL);
        Arrivals = InterlockedCompareExchange(&Test.Arrivals, 0, 0);
        Removals = InterlockedCompareExchange(&Test.Removals, 0, 0);
        ok(Arrivals == (I == 2 ? 2 : 1), "Step %lu arrivals %ld\n", I, Arrivals);
        ok(Removals == (I == 0 ? 0 : 1), "Step %lu removals %ld\n", I, Removals);
        if (I != 1)
            CheckRootControl(Log->Resources, TRUE);
    }
    Status = IoUnregisterPlugPlayNotificationEx(Cookie);
    ok_eq_hex(Status, STATUS_SUCCESS);
}

START_TEST(IoAcpiOsc)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    PDRIVER_OBJECT Driver;
    PDEVICE_OBJECT *List;
    static const UCHAR Calls[] = {1, 2, 2, 1, 1, 2, 0, 2, 2, 2, 2, 2, 2, 2, 2};
    static const UCHAR Granted[] = {0, 0xff, 0, 0, 0, 0x15, 0, 0, 0, 0, 0x1d, 0, 0, 0, 0};
    ULONG Count = 0, Size, I, J, Support, Control;
    BOOLEAN Full;
    NTSTATUS Status;
    OSC_LOG Log[RTL_NUMBER_OF(Calls)] = {0};
    PDEVICE_OBJECT Fixture = NULL;

    C_ASSERT(RTL_NUMBER_OF(Calls) == OSC_SCOPES);
    C_ASSERT(RTL_NUMBER_OF(Granted) == OSC_SCOPES);

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    if (skip(NT_SUCCESS(Status), "ACPI driver status %lx\n", Status))
        return;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    Size = (Count + 16) * sizeof(*List);
    List = (PDEVICE_OBJECT *)ExAllocatePoolWithTag(NonPagedPool, Size, 'csOK');
    if (List)
    {
        Status = IoEnumerateDeviceObjectList(Driver, List, Size, &Count);
        for (I = 0; NT_SUCCESS(Status) && I < Count; ++I)
        {
            if (!Fixture && (List[I]->Flags & DO_BUS_ENUMERATED_DEVICE) && ReadLog(List[I], Log, FALSE))
                Fixture = List[I];
            else
                ObDereferenceObject(List[I]);
        }
        ExFreePoolWithTag((PVOID)List, 'csOK');
    }
    ObDereferenceObject(Driver);
    if (skip(Fixture != NULL, "Load IoAcpiOsc.asl\n"))
        return;
    if (CheckRootControl(Log->Resources, FALSE) && (Log->Init == 2 || Log->Init == 3))
        CheckSlotEvents(Fixture, Log);
    ObDereferenceObject(Fixture);
    Full = Log[0].Call[0].Support == 0x2cde75;
    for (I = 0; I < RTL_NUMBER_OF(Log); ++I)
    {
        ok(Log[I].Calls == Calls[I], "scope %lu: %u calls, expected %u\n", I, Log[I].Calls, Calls[I]);
        ok(Log[I].Phase == (I && Calls[I] ? 2 : 0), "scope %lu: phase %u\n", I, Log[I].Phase);
        if (I)
        {
            ok(Log[I].Init == 1, "root %lu: _INI marker %u\n", I, Log[I].Init);
            ok(Log[I].Resources == 1, "root %lu: first _CRS marker %u\n", I, Log[I].Resources);
        }
        for (J = 0; J < min(Log[I].Calls, Calls[I]); ++J)
        {
            OSC_CALL *Call = &Log[I].Call[J];

            Support = I ? (Full ? 0x1f : 0x17) : (Full ? 0x2cde75 : 0x804);
            Control = I ? (Full ? 0x9d : 0x1d) : 0;
            if (J)
                Control &= Granted[I];
            ok(Call->Uuid == (I ? 2 : 1), "%lu.%lu UUID %u\n", I, J, Call->Uuid);
            ok(Call->Revision == 1, "%lu.%lu revision %u\n", I, J, Call->Revision);
            ok(Call->Count == (I ? 3 : 2), "%lu.%lu count %u\n", I, J, Call->Count);
            ok(Call->Length == (I ? 12 : 8), "%lu.%lu length %u\n", I, J, Call->Length);
            ok(Call->Flags == (I && !J), "%lu.%lu flags %lx\n", I, J, Call->Flags);
            ok(Call->Support == Support, "%lu.%lu support %lx, expected %lx\n", I, J, Call->Support, Support);
            ok(Call->Control == Control, "%lu.%lu control %lx, expected %lx\n", I, J, Call->Control, Control);
        }
    }
}
