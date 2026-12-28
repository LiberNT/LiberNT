/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The deepest state in which the firmware lets a PCI device wake the system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/acpi/wake.c"
#include <hostrt.h>

#define NONE (-1)

static struct acpi_device Function;
static int S3D, S3W;

ACPI_STATUS acpi_evaluate_integer(ACPI_HANDLE Handle, ACPI_STRING Name, struct acpi_object_list *Arguments, unsigned long long *Data)
{
    int Value = !strcmp(Name, "_S3D") ? S3D : !strcmp(Name, "_S3W") ? S3W : NONE;

    (void)Handle; (void)Arguments;
    if (Value == NONE)
        return AE_NOT_FOUND;
    *Data = Value;
    return AE_OK;
}

BOOLEAN AcpiFindPciDeviceInNamespace(ULONG Segment, ULONG Bus, ULONG Device, ULONG Number, ACPI_HANDLE *Handle)
{
    HOST_CHECK(Segment == 0 && Bus == 0 && Device == 5 && Number == 0);
    *Handle = &Function;
    return TRUE;
}

int acpi_bus_get_device(ACPI_HANDLE Handle, struct acpi_device **Device)
{
    HOST_CHECK(Handle == &Function);
    *Device = &Function;
    return 0;
}

static VOID Firmware(const char *Name, int WakeSleepState, int SleepState, int WakeState, SYSTEM_POWER_STATE SystemWake, DEVICE_POWER_STATE DeviceWake)
{
    union { ACPI_PCI_WAKE_INPUT_BUFFER Input; ACPI_PCI_WAKE_INFORMATION Output; } Buffer;
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    memset(&Function, 0, sizeof(Function));
    Function.wakeup.flags.valid = WakeSleepState != NONE;
    Function.wakeup.sleep_state = WakeSleepState;
    S3D = SleepState;
    S3W = WakeState;

    memset(&Buffer, 0, sizeof(Buffer));
    Buffer.Input.Signature = ACPI_PCI_WAKE_INPUT_BUFFER_SIGNATURE;
    Buffer.Input.Device = 5;
    Irp->AssociatedIrp.SystemBuffer = &Buffer;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(Buffer.Input);
    Stack->Parameters.DeviceIoControl.OutputBufferLength = sizeof(Buffer.Output);
    HOST_CHECK(AcpiQueryWakeForPciDeviceIoctl(Irp) == STATUS_SUCCESS && Irp->IoStatus.Information == sizeof(Buffer.Output));
    HOST_CHECK_MSG(Buffer.Output.SystemWake == (ULONG)SystemWake, "%s: wakes from S%d", Name, (int)Buffer.Output.SystemWake - PowerSystemWorking);
    HOST_CHECK_MSG(Buffer.Output.DeviceWake == (ULONG)DeviceWake, "%s: wakes in D%d", Name, (int)Buffer.Output.DeviceWake - PowerDeviceD0);
    HOST_CHECK(Buffer.Output.DeviceState[PowerSystemSleeping3] == (ULONG)(SleepState == NONE ? PowerDeviceUnspecified : PowerDeviceD0 + SleepState));
    free(Irp);
}

/* What the PCI driver of Windows 11 reports for a function that signals a wake-up from every state */
int main(void)
{
    Firmware("no _PRW", NONE, NONE, NONE, PowerSystemUnspecified, PowerDeviceUnspecified);
    Firmware("_PRW from S3", 3, NONE, NONE, PowerSystemSleeping3, PowerDeviceD3);
    Firmware("_PRW from S3 and _S3W 2", 3, NONE, 2, PowerSystemSleeping3, PowerDeviceD2);
    Firmware("_PRW from S3 and _S3W 3", 3, NONE, 3, PowerSystemSleeping3, PowerDeviceD3);
    Firmware("_PRW from S4", 4, NONE, NONE, PowerSystemHibernate, PowerDeviceD3);
    Firmware("_PRW from S1", 1, NONE, NONE, PowerSystemSleeping1, PowerDeviceD3);
    return HOST_CHECK_DONE();
}
