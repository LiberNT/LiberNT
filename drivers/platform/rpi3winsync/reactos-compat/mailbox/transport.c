/*
 * PROJECT:     LiberNT Raspberry Pi mailbox
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Complete RPIQ requests through the shared firmware transport
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#ifndef UNIT_TEST
#include "precomp.h"
#include "register.h"
#include "device.h"
#include "mailbox.h"
#include <libernt/rpiq_mailbox.h>
#include <libernt/drivers/fdtdrv.h>
#include <debug.h>

NTSTATUS
RpiqMailboxWrite(DEVICE_CONTEXT *Device, ULONG Channel, ULONG Value, WDFREQUEST Request)
{
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL && Device->FirmwareMailbox);
    if (Channel != MAILBOX_CHANNEL_VCHIQ || Request)
    {
        DPRINT1("RPIQ: unsupported raw mailbox write on channel %lu\n", Channel);
        return STATUS_INVALID_PARAMETER;
    }
    return RpiqFirmwareVchiq(Device->FirmwareMailbox, Value);
}

NTSTATUS
RpiqMailboxProperty(DEVICE_CONTEXT *Device, const VOID *Input, ULONG Bytes, ULONG Channel, WDFREQUEST Request)
{
    PVOID Output;
    NTSTATUS Status;
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL && Device->FirmwareMailbox);
    if (Channel != MAILBOX_CHANNEL_PROPERTY_ARM_VC || !Request)
    {
        DPRINT1("RPIQ: invalid property request\n");
        return STATUS_INVALID_PARAMETER;
    }
    Status = WdfRequestRetrieveOutputBuffer(Request, Bytes, &Output, NULL);
    if (!NT_SUCCESS(Status)) return Status;
    RtlMoveMemory(Output, Input, Bytes);
    Status = RpiqFirmwareProperty(Device->FirmwareMailbox, Output, Bytes);
    if (NT_SUCCESS(Status))
        WdfRequestCompleteWithInformation(Request, Status, Bytes);
    return Status;
}
#endif

static NTSTATUS
RpiqValidateEnabledNodes(FDT_DRIVER_TREE *Tree, ULONG Node)
{
    ULONG Length;
    PCSTR State;

    for (; Node != FDT_NO_NODE; Node = FdtDriverFindParentNode(Tree, Node))
    {
        State = FdtGetProperty(&Tree->Fdt, Node, "status", &Length);
        if (State && !((Length == 5 && RtlCompareMemory(State, "okay", 5) == 5) ||
                       (Length == 3 && RtlCompareMemory(State, "ok", 3) == 3)))
            return STATUS_NOT_FOUND;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
RpiqCreateHdmiChild(WDFDEVICE Device)
{
    DECLARE_CONST_UNICODE_STRING(DeviceId, L"RPIQ\\RPI4HDMI");
    DECLARE_CONST_UNICODE_STRING(InstanceId, L"0");
    DECLARE_CONST_UNICODE_STRING(Description, L"Raspberry Pi 4 HDMI0 Audio");
    UNICODE_STRING EnumeratorName;
    UNICODE_STRING AcpiName = RTL_CONSTANT_STRING(L"ACPI");
    WCHAR Enumerator[16];
    ULONG Required, Node, Length;
    PCSTR State;
    FDT_DRIVER_TREE Tree = {0};
    BOOLEAN FirmwareDisplay = FALSE;
    PWDFDEVICE_INIT ChildInit;
    WDFDEVICE Child;
    NTSTATUS Status;

    PAGED_CODE();
    NT_ASSERT(Device != NULL);
    Status = WdfDeviceQueryProperty(Device, DevicePropertyEnumeratorName,
                                    sizeof(Enumerator), Enumerator, &Required);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Required < sizeof(WCHAR) || Required > sizeof(Enumerator) ||
        Required % sizeof(WCHAR) || Enumerator[Required / sizeof(WCHAR) - 1])
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    RtlInitUnicodeString(&EnumeratorName, Enumerator);
    if (!RtlEqualUnicodeString(&EnumeratorName, &AcpiName, TRUE))
        return STATUS_SUCCESS;

    Status = FdtDriverOpenByCompatible("brcm,bcm2711-hdmi0", &Tree);
    if (NT_SUCCESS(Status))
    {
        State = FdtGetProperty(&Tree.Fdt, Tree.Node, "status", &Length);
        FirmwareDisplay = State && Length == 9 && RtlCompareMemory(State, "disabled", 9) == 9;
        Node = FirmwareDisplay ? FdtDriverFindParentNode(&Tree, Tree.Node) : Tree.Node;
        Status = RpiqValidateEnabledNodes(&Tree, Node);
    }
    FdtDriverClose(&Tree);
    if (NT_SUCCESS(Status) && FirmwareDisplay)
    {
        Status = FdtDriverOpenByCompatible("raspberrypi,rpi-firmware-kms-2711", &Tree);
        if (NT_SUCCESS(Status))
            Status = RpiqValidateEnabledNodes(&Tree, Tree.Node);
        FdtDriverClose(&Tree);
    }
    if (Status == STATUS_NOT_FOUND || Status == STATUS_OBJECT_NAME_NOT_FOUND ||
        Status == STATUS_OBJECT_PATH_NOT_FOUND)
        return STATUS_SUCCESS;
    if (!NT_SUCCESS(Status))
        return Status;

    ChildInit = WdfPdoInitAllocate(Device);
    if (!ChildInit)
        return STATUS_INSUFFICIENT_RESOURCES;
    WdfDeviceInitSetDeviceType(ChildInit, FILE_DEVICE_SOUND);
    Status = WdfPdoInitAssignDeviceID(ChildInit, &DeviceId);
    if (NT_SUCCESS(Status))
        Status = WdfPdoInitAddHardwareID(ChildInit, &DeviceId);
    if (NT_SUCCESS(Status))
        Status = WdfPdoInitAssignInstanceID(ChildInit, &InstanceId);
    if (NT_SUCCESS(Status))
        Status = WdfPdoInitAddDeviceText(ChildInit, &Description, &Description, 0x409);
    if (!NT_SUCCESS(Status))
    {
        WdfDeviceInitFree(ChildInit);
        return Status;
    }
    WdfPdoInitSetDefaultLocale(ChildInit, 0x409);
    Status = WdfDeviceCreate(&ChildInit, WDF_NO_OBJECT_ATTRIBUTES, &Child);
    if (!NT_SUCCESS(Status))
    {
        WdfDeviceInitFree(ChildInit);
        return Status;
    }
    NT_ASSERT(ChildInit == NULL);
    Status = WdfFdoAddStaticChild(Device, Child);
    if (!NT_SUCCESS(Status))
        WdfObjectDelete(Child);
    return Status;
}
