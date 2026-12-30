/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ACPI driver reads the debugging device Path only as REG_SZ
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef TEST_TPM2_POWER
#include <ntddk.h>
#include <hostrt.h>
#include <stdlib.h>

static BOOLEAN Awake, Passed, FailWake, FailIssue, MissFirst, StopBeforeRetry;
static ULONG Requests, Accesses, Shutdowns, LastCode, LastType;

static ULONG Control[32];
static UCHAR Command[32], Response[32];
static void Write(volatile ULONG *Register, ULONG Value);
#undef READ_REGISTER_ULONG
#undef WRITE_REGISTER_ULONG
#undef READ_REGISTER_UCHAR
#undef WRITE_REGISTER_UCHAR
#define READ_REGISTER_ULONG(P) (Accesses++, *(P))
#define WRITE_REGISTER_ULONG(P, V) Write(P, V)
#define READ_REGISTER_UCHAR(P) (Accesses++, *(P))
#define WRITE_REGISTER_UCHAR(P, V) (Accesses++, *(P) = (V))
#include "drivers/platform/tpm2/tpm2.c"

/* The TPM runs what is in the command buffer when the start register is set */
static void Write(volatile ULONG *Register, ULONG Value)
{
    Accesses++;
    HOST_CHECK(Awake);
    if (Register == Control + CRB_CTRL_START / sizeof(ULONG) && Value)
    {
        LastCode = Tpm2ReadBigEndian32(Command + 6);
        LastType = (Command[10] << 8) | Command[11];
        if (LastCode == 0x145)
        {
            HOST_CHECK(Tpm2ReadBigEndian32(Command + 2) == 12 && Command[0] == 0x80 && Command[1] == 1);
            Shutdowns++;
        }
    }
    *Register = 0;
}

NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT Object, const GUID *Guid, PUNICODE_STRING Name, PUNICODE_STRING Link)
{
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI Remove(PDEVICE_OBJECT Object, PIRP Irp)
{
    HOST_CHECK(IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_REMOVE_DEVICE);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static PIRP Packet(PDEVICE_OBJECT Object, UCHAR Major)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->DeviceObject = Object;
    Stack->MajorFunction = Major;
    if (Major == IRP_MJ_POWER)
        Stack->MinorFunction = IRP_MN_SET_POWER;
    return Irp;
}

static NTSTATUS NTAPI BusPower(PDEVICE_OBJECT Object, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    KIRQL Old = HostIrql;
    NTSTATUS Status = STATUS_SUCCESS;

    HOST_CHECK(!(Object->Flags & DO_POWER_PAGABLE) || Old == PASSIVE_LEVEL);
    if (Stack->Parameters.Power.Type == SystemPowerState)
        Passed = TRUE;
    else if (FailWake && Stack->Parameters.Power.State.DeviceState == PowerDeviceD0)
        Status = STATUS_DEVICE_REMOVED;
    else
        Awake = Stack->Parameters.Power.State.DeviceState == PowerDeviceD0;
    Irp->IoStatus.Status = Status;
    HostIrql = DISPATCH_LEVEL;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    HostIrql = Old;
    return Status;
}

POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT Object, POWER_STATE_TYPE Type, POWER_STATE State)
{
    HOST_CHECK(Type == DevicePowerState && (State.DeviceState != PowerDeviceD0 || Awake));
    HOST_CHECK(State.DeviceState == PowerDeviceD0 || HostIrql == PASSIVE_LEVEL);
    return State;
}

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT Object, UCHAR Minor, POWER_STATE State,
                                 PREQUEST_POWER_COMPLETE Done, PVOID Context, PIRP *Out)
{
    PIRP Irp;
    PIO_STACK_LOCATION Stack;
    KIRQL Old = HostIrql;

    Requests++;
    HOST_CHECK(Passed && Minor == IRP_MN_SET_POWER && !Out);
    if (FailIssue || (MissFirst && Requests == 1))
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp = Packet(Object, IRP_MJ_POWER);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->Parameters.Power.Type = DevicePowerState;
    Stack->Parameters.Power.State = State;
    HostIrql = (Object->Flags & DO_POWER_PAGABLE) ? PASSIVE_LEVEL : DISPATCH_LEVEL;
    Tpm2Power(Object, Irp);
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    HOST_CHECK(Irp->CurrentLocation == 3 && ((PIRP)Context)->CurrentLocation == 2);
    HostIrql = Old;
    Done(Object, Minor, State, Context, &Irp->IoStatus);
    free(Irp);
    return STATUS_PENDING;
}

static void SystemSet(PDEVICE_OBJECT Object, SYSTEM_POWER_STATE State)
{
    PIRP Irp = Packet(Object, IRP_MJ_POWER);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Requests = 0;
    Passed = FALSE;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = State;
    HostIrql = (Object->Flags & DO_POWER_PAGABLE) ? PASSIVE_LEVEL : DISPATCH_LEVEL;
    Tpm2Power(Object, Irp);
    HostIrql = PASSIVE_LEVEL;
    if (StopBeforeRetry)
    {
        HOST_CHECK(HostQueuedWorkItems() == 1);
        Tpm2StopHardware(Object->DeviceExtension);
        Accesses = 0;
    }
    HostRunWorkItems();
    HOST_CHECK(Passed && Requests == ((MissFirst || FailIssue) && !StopBeforeRetry ? 2 : 1));
    HOST_CHECK(Irp->CurrentLocation == 3 && Irp->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(Awake == (State == PowerSystemWorking && !FailIssue && !FailWake && !StopBeforeRetry));
    Awake = State == PowerSystemWorking && !FailIssue && !FailWake && !StopBeforeRetry;
    free(Irp);
}

static NTSTATUS Submit(PDEVICE_OBJECT Object)
{
    PIRP Irp = Packet(Object, IRP_MJ_DEVICE_CONTROL);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    UCHAR Buffer[32] = {0x80, 1, 0, 0, 0, 12, 0, 0, 1, 0x7b, 0, 1};
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_TPM2_SUBMIT_COMMAND;
    Stack->Parameters.DeviceIoControl.InputBufferLength = 12;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = sizeof(Buffer);
    Irp->AssociatedIrp.SystemBuffer = Buffer;
    NTSTATUS Status = Tpm2DeviceControl(Object, Irp);
    HOST_CHECK(Irp->IoStatus.Information == (NT_SUCCESS(Status) ? 13 : 0));
    if (NT_SUCCESS(Status))
        HOST_CHECK(Buffer[12] == 0x55);
    free(Irp);
    return Status;
}

NTSTATUS NTAPI IoSetDeviceInterfaceState(PUNICODE_STRING Name, BOOLEAN Enable)
{
    return STATUS_SUCCESS;
}

VOID NTAPI MmUnmapIoSpace(PVOID Address, SIZE_T Length)
{
    HOST_CHECK(Address != NULL && Length != 0);
}

static void Cycle(ULONG Flags)
{
    DRIVER_OBJECT Driver = {0}, Bus = {0};
    DEVICE_OBJECT Lower = {0};
    PDEVICE_OBJECT Object;
    PTPM2_DEVICE_EXTENSION Device;

    Awake = TRUE;
    Accesses = 0;
    Lower.DriverObject = &Bus;
    Lower.StackSize = 1;
    Lower.Flags = Flags;
    Bus.MajorFunction[IRP_MJ_POWER] = BusPower;
    HOST_CHECK(Tpm2AddDevice(&Driver, &Lower) == STATUS_SUCCESS);
    Object = Driver.DeviceObject;
    if (!Object)
        return;
    HOST_CHECK((Object->Flags & DO_POWER_PAGABLE) == Flags);
    Device = Object->DeviceExtension;
    Device->Started = TRUE;
    Device->ControlArea = (PVOID)Control;
    Device->CommandBuffer = Command;
    Device->ResponseBuffer = Response;
    Device->CommandSize = sizeof(Command);
    Device->ResponseSize = sizeof(Response);
    Device->InterfaceType = TPM2_INTERFACE_CRB;
    Device->StartMethod = TPM2_START_METHOD_CRB;
    Response[0] = 0x80;
    Response[1] = Response[11] = 1;
    Response[5] = 13;
    Response[12] = 0x55;
    HOST_CHECK(Submit(Object) == STATUS_SUCCESS && Command[9] == 0x7b);
    Shutdowns = 0;
    SystemSet(Object, PowerSystemSleeping3);
    HOST_CHECK(Shutdowns == 1 && LastCode == 0x145 && LastType == 1);
    Accesses = 0;
    HOST_CHECK(Submit(Object) == STATUS_DEVICE_NOT_READY);
    HOST_CHECK(!Accesses);
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(Submit(Object) == STATUS_SUCCESS && Accesses && !Device->CommandActive);
    HOST_CHECK(Shutdowns == 1);
    SystemSet(Object, PowerSystemHibernate);
    HOST_CHECK(Shutdowns == 2 && LastCode == 0x145 && LastType == 1);
    /* One notification must suffice when only the first allocation fails. */
    MissFirst = TRUE;
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(Submit(Object) == STATUS_SUCCESS);
    HOST_CHECK(!Device->Suspended);
    HOST_CHECK(Device->RemoveLock.Common.IoCount == 1);
    HOST_CHECK(!HostQueuedWorkItems());
    SystemSet(Object, PowerSystemSleeping3);
    HOST_CHECK(Shutdowns == 3 && LastCode == 0x145 && LastType == 1);
    MissFirst = FALSE;
    FailIssue = TRUE;
    SystemSet(Object, PowerSystemWorking);
    Accesses = 0;
    HOST_CHECK(Submit(Object) == STATUS_DEVICE_NOT_READY);
    HOST_CHECK(!Accesses && !HostQueuedWorkItems());
    HOST_CHECK(Device->RemoveLock.Common.IoCount == 1);
    FailIssue = FALSE;
    FailWake = TRUE;
    SystemSet(Object, PowerSystemWorking);
    FailWake = FALSE;
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(Submit(Object) == STATUS_SUCCESS && Shutdowns == 3);
    SystemSet(Object, PowerSystemShutdown);
    HOST_CHECK(Shutdowns == 4 && LastCode == 0x145 && LastType == 0);
    HOST_CHECK(Device->RemoveLock.Common.IoCount == 1);
    StopBeforeRetry = MissFirst = TRUE;
    SystemSet(Object, PowerSystemWorking);
    StopBeforeRetry = MissFirst = FALSE;
    HOST_CHECK(!Accesses && !Device->Started);
    HOST_CHECK(!HostQueuedWorkItems() && Device->RemoveLock.Common.IoCount == 1);
    PIRP Irp = Packet(Object, IRP_MJ_PNP);
    IoGetCurrentIrpStackLocation(Irp)->MinorFunction = IRP_MN_REMOVE_DEVICE;
    Bus.MajorFunction[IRP_MJ_PNP] = Remove;
    HOST_CHECK(Tpm2Pnp(Object, Irp) == STATUS_SUCCESS);
    HOST_CHECK(!Lower.AttachedDevice && !Driver.DeviceObject && Irp->CurrentLocation == 3);
    free(Irp);
    HOST_CHECK(!HostQueuedWorkItems() && HostPoolAllocations == HostPoolFrees);
}

int main(void)
{
    Cycle(0);
    Cycle(DO_POWER_PAGABLE);
    return HOST_CHECK_DONE();
}

#else
#include "drivers/bus/acpi/acpienum.c"
#include <hostrt.h>
#include <hostregistry.h>

static char LookedUp[128];
static int Lookups;
static int DeviceHandle;

ACPI_STATUS AcpiGetHandle(ACPI_HANDLE Parent, const char *Pathname, ACPI_HANDLE *RetHandle)
{
    Lookups++;
    snprintf(LookedUp, sizeof(LookedUp), "%s", Pathname);
    if (strcmp(Pathname, "\\_SB.UAR1"))
        return AE_NOT_FOUND;
    *RetHandle = &DeviceHandle;
    return AE_OK;
}

static ACPI_HANDLE Run(PCWSTR Name, ULONG Type, const VOID *Data, ULONG Length)
{
    HostRegistrySet(Name, Type, Data, Length, sizeof(UNICODE_STRING));
    LookedUp[0] = 0;
    Lookups = 0;
    return BuspGetDebuggerDevice();
}

int main(void)
{
    static const WCHAR Text[] = L"\\_SB.UAR1";
    static const UCHAR Binary[16] = { 0 };
    static const ULONG Number = 0x00200010;
    ACPI_HANDLE Handle;

    Handle = Run(L"Path", REG_BINARY, Binary, sizeof(Binary));
    HOST_CHECK_MSG(!HostRegistryOverruns, "a binary Path overran the string it was read into");
    HOST_CHECK_MSG(Handle == NULL && Lookups == 0, "a binary Path was looked up");
    Handle = Run(L"Path", REG_DWORD, &Number, sizeof(Number));
    HOST_CHECK_MSG(Handle == NULL && Lookups == 0, "a number Path was looked up");
    Handle = Run(L"Path", REG_SZ, Text, sizeof(Text));
    HOST_CHECK_MSG(Handle == &DeviceHandle && !strcmp(LookedUp, "\\_SB.UAR1") && !HostRegistryOverruns,
                   "a string Path did not find its device");
    return HOST_CHECK_DONE();
}
#endif
