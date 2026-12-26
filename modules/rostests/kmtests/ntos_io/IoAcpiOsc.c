/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check platform and PCI host bridge negotiations from IoAcpiOsc.asl
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <acpiioct.h>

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
ReadLog(PDEVICE_OBJECT Device, OSC_LOG *Log)
{
    ACPI_EVAL_INPUT_BUFFER Input;
    UCHAR Buffer[640];
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Buffer;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    RtlCopyMemory(Input.MethodName, "OSLG", 4);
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
    if (Status != STATUS_SUCCESS || IoStatus.Information < FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument[0].Data) + 7 * sizeof(*Log) ||
        Output->Signature != ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE || Output->Count != 1 ||
        Output->Argument[0].Type != ACPI_METHOD_ARGUMENT_BUFFER || Output->Argument[0].DataLength != 7 * sizeof(*Log))
        return FALSE;
    RtlCopyMemory(Log, Output->Argument[0].Data, 7 * sizeof(*Log));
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

static VOID
CheckRootControl(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\PCI");
    PDRIVER_OBJECT Driver;
    PDEVICE_OBJECT *List;
    PCI_COMMON_CONFIG Config = {0};
    ULONG Bus, Address, Count = 0, Size, I, J, At;
    NTSTATUS Status;
    BOOLEAN Seen = FALSE;

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    if (skip(NT_SUCCESS(Status), "PCI driver status %lx\n", Status))
        return;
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
                    trace("PCIe offset %lx Root Control %x\n", At, Port->RootControl.AsUSHORT);
                }
                else
                    ok(FALSE, "Missing PCIe capability at %lx\n", At);
            }
            ObDereferenceObject(Device);
        }
        ExFreePoolWithTag((PVOID)List, 'csOK');
    }
    ObDereferenceObject(Driver);
    skip(Seen, "Add pcie-root-port at 00:14.0\n");
}

START_TEST(IoAcpiOsc)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    PDRIVER_OBJECT Driver;
    PDEVICE_OBJECT *List;
    static const UCHAR Calls[] = {1, 2, 2, 1, 1, 2, 0};
    ULONG Count = 0, Size, I, J, Support, Control;
    BOOLEAN Full;
    NTSTATUS Status;
    OSC_LOG Log[RTL_NUMBER_OF(Calls)];
    BOOLEAN Found = FALSE;

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    if (skip(NT_SUCCESS(Status), "ACPI driver status %lx\n", Status))
        return;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    Size = (Count + 16) * sizeof(*List);
    List = ExAllocatePoolWithTag(NonPagedPool, Size, 'csOK');
    if (List)
    {
        Status = IoEnumerateDeviceObjectList(Driver, List, Size, &Count);
        for (I = 0; NT_SUCCESS(Status) && I < Count; ++I)
        {
            if (!Found && (List[I]->Flags & DO_BUS_ENUMERATED_DEVICE))
                Found = ReadLog(List[I], Log);
            ObDereferenceObject(List[I]);
        }
        ExFreePoolWithTag(List, 'csOK');
    }
    ObDereferenceObject(Driver);
    if (skip(Found, "Load IoAcpiOsc.asl\n"))
        return;
    CheckRootControl();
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

            Support = I ? (Full ? 0x1f : 0x11) : (Full ? 0x2cde75 : 0x804);
            Control = I ? (Full ? 0x9d : 0x14) : 0;
            if (J && I == 2)
                Control = 0;
            if (J && I == 5)
                Control &= 0x15;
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
