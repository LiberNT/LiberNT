/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registers of the firmware that share a page are mapped once, and only so many pages stay mapped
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

#include "ntos/bus/regmap.c"
#include <hostrt.h>

static struct { ULONGLONG Address; BOOLEAN Mapped; } Pages[256];
static ULONG Maps, Open;
static BOOLEAN Fail;

BOOLEAN LbpAmlOwned(VOID) { return TRUE; }

PVOID NTAPI
MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Size, MEMORY_CACHING_TYPE Type)
{
    HOST_CHECK(Size == PAGE_SIZE && Type == MmNonCached && !(Address.LowPart & (PAGE_SIZE - 1)));
    if (Fail)
        return NULL;
    Pages[Maps].Address = Address.QuadPart;
    Pages[Maps].Mapped = TRUE;
    Open++;
    return (PVOID)((ULONG_PTR)(++Maps) << 20);
}

VOID NTAPI
MmUnmapIoSpace(PVOID Memory, SIZE_T Size)
{
    ULONG Index = (ULONG)((ULONG_PTR)Memory >> 20) - 1;

    HOST_CHECK(Size == PAGE_SIZE && Index < Maps && Pages[Index].Mapped);
    Pages[Index].Mapped = FALSE;
    Open--;
}

/* The register is behind the address that comes back, and its page is still mapped */
static BOOLEAN
Reaches(ULONGLONG Address, ULONG Width)
{
    PHYSICAL_ADDRESS Physical = {.QuadPart = (LONGLONG)Address};
    ULONG_PTR Memory = (ULONG_PTR)LbpMapRegister(Physical, Width);
    ULONG Index = (ULONG)(Memory >> 20) - 1;

    return Memory && Index < Maps && Pages[Index].Mapped && Pages[Index].Address + (Memory & 0xFFFFF) == Address;
}

int main(void)
{
    ULONG I;

    for (I = 0; I < 1000; I++)
        HOST_CHECK(Reaches(0xFED40000 + (I & 0x3FF) * 4, 4));
    HOST_CHECK(Maps == 1 && Open == 1);
    HOST_CHECK(Reaches(0xFED40FFF, 1) && Maps == 1);
    HOST_CHECK(Reaches(0xFED41000, 8) && Maps == 2);
    /* The same low half further up is another page */
    HOST_CHECK(Reaches(0x4FED40010, 4) && Maps == 3);
    HOST_CHECK(Reaches(0, 1) && Maps == 4);

    for (I = 4; I < REGISTER_PAGES; I++)
        HOST_CHECK(Reaches(0x100000 + I * PAGE_SIZE, 4));
    HOST_CHECK(Maps == REGISTER_PAGES && Open == REGISTER_PAGES);
    /* A page more takes the place of the one unused for the longest time */
    HOST_CHECK(Reaches(0xFED40000, 4) && Maps == REGISTER_PAGES);
    HOST_CHECK(Reaches(0x900000, 4) && Maps == REGISTER_PAGES + 1 && Open == REGISTER_PAGES);
    HOST_CHECK(Reaches(0xFED40000, 4) && Maps == REGISTER_PAGES + 1);
    HOST_CHECK(!Pages[1].Mapped);
    /* Without a mapping the pages at hand stay */
    Fail = TRUE;
    HOST_CHECK(!Reaches(0xA00000, 4) && Open == REGISTER_PAGES);
    HOST_CHECK(Reaches(0x900000, 4) && Reaches(0x4FED40010, 4));
    Fail = FALSE;
    HOST_CHECK(Reaches(0xA00000, 4) && Open == REGISTER_PAGES && Maps == REGISTER_PAGES + 2);
    for (I = 0; I < 100; I++)
        HOST_CHECK(Reaches(0x2000000 + (I % 40) * PAGE_SIZE, 2) && Open == REGISTER_PAGES);
    return HOST_CHECK_DONE();
}

#endif
