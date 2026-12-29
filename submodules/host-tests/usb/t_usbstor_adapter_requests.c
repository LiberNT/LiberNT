/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     usbstor refuses on its adapter object the requests that only a disk object can serve
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbstor/disk.c"
#include "drivers/usb/usbstor/usbstor.c"
#include "drivers/usb/usbstor/queue.c"
#include "drivers/usb/usbstor/fdo.c"
#include "drivers/usb/usbstor/error.c"
#include <hostrt.h>
#include <string.h>

static FDO_DEVICE_EXTENSION Fdo;
static PDO_DEVICE_EXTENSION Pdo;
static DEVICE_OBJECT FdoObject, PdoObject;
static ULONG Assertions, PassThroughs, Queued;
static ULONG_PTR Information;

VOID RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message)
{
    fprintf(stderr, "ASSERT(%s)\n", (PCSTR)FailedAssertion);
    Assertions++;
}

NTSTATUS SptiHandleScsiPassthru(PDEVICE_OBJECT DeviceObject, PIRP Irp, ULONG MaximumTransferLength, ULONG MaximumPhysicalPages)
{
    PassThroughs++;
    return STATUS_SUCCESS;
}

static PIRP Current;
static PIRP InFlightPower;

VOID NTAPI IoStartPacket(PDEVICE_OBJECT Device, PIRP Irp, PULONG Key, PDRIVER_CANCEL Cancel)
{
    HOST_CHECK(Device == &FdoObject && Current == NULL);
    HOST_CHECK(!Fdo.RequestTimerIrp);
    Current = Irp;
    Queued++;
}

VOID NTAPI IoStartNextPacket(PDEVICE_OBJECT Device, BOOLEAN Cancel)
{
    HOST_CHECK(Device == &FdoObject && Current != NULL);
    Current = NULL;
}

/* A transfer ends in the DPC of the host controller */
static VOID FinishPacket(VOID)
{
    PIRP Irp = Current;
    KIRQL Old;

    if (!Irp)
        return;
    KeRaiseIrql(DISPATCH_LEVEL, &Old);
    USBSTOR_QueueTerminateRequest(&FdoObject, Irp, FALSE);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    USBSTOR_QueueNextRequest(&FdoObject);
    KeLowerIrql(Old);
}

static NTSTATUS Send(PDEVICE_OBJECT Device, UCHAR Major, ULONG Code, PVOID Buffer, ULONG Length)
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack;
    ULONG Completed = HostCompletedIrps;
    NTSTATUS Status;

    Irp->AssociatedIrp.SystemBuffer = Buffer;
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = Major;
    Stack->DeviceObject = Device;
    if (Major == IRP_MJ_SCSI)
    {
        Stack->Parameters.Others.Argument1 = Buffer;
        Status = USBSTOR_DispatchScsi(Device, Irp);
    }
    else
    {
        Stack->Parameters.DeviceIoControl.IoControlCode = Code;
        Stack->Parameters.DeviceIoControl.InputBufferLength = Length;
        Stack->Parameters.DeviceIoControl.OutputBufferLength = Length;
        Status = USBSTOR_DispatchDeviceControl(Device, Irp);
    }
    Information = Irp->IoStatus.Information;
    HOST_CHECK_MSG(HostCompletedIrps - Completed == (Status != STATUS_PENDING), "major %u, code %#x: completed %u times",
                   Major, (unsigned)Code, (unsigned)(HostCompletedIrps - Completed));
    return Status;
}

static POWER_STATE ExpectedPower;
static NTSTATUS DeviceAnswer;
static ULONG PowerRequests, DeviceCalls;
static BOOLEAN Powered = TRUE;

POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT Device, POWER_STATE_TYPE Type, POWER_STATE State)
{
    HOST_CHECK(Device == &FdoObject && Type == DevicePowerState);
    return State;
}

static PIRP Submit(UCHAR Operation)
{
    static SCSI_REQUEST_BLOCK Requests[64];
    static ULONG Used;
    PSCSI_REQUEST_BLOCK Srb = &Requests[Used++];
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->MajorFunction = IRP_MJ_SCSI;
    Stack->DeviceObject = &PdoObject;
    Stack->Parameters.Scsi.Srb = Srb;
    Srb->Function = SRB_FUNCTION_EXECUTE_SCSI;
    Srb->Cdb[0] = Operation;
    Srb->SrbFlags = SRB_FLAGS_NO_DATA_TRANSFER;
    Srb->OriginalRequest = Irp;
    HOST_CHECK(USBSTOR_DispatchScsi(&PdoObject, Irp) == STATUS_PENDING);
    return Irp;
}

static PIRP ChangePower(DEVICE_POWER_STATE State)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.Type = DevicePowerState;
    Stack->Parameters.Power.State.DeviceState = State;
    Stack->DeviceObject = &FdoObject;
    ExpectedPower.DeviceState = State;
    HOST_CHECK(USBSTOR_DispatchPower(&FdoObject, Irp) == STATUS_PENDING);
    return Irp;
}

static BOOLEAN DelayPower;

static VOID AnswerPower(NTSTATUS Status)
{
    PIRP Irp = InFlightPower;

    HOST_CHECK(Irp != NULL);
    if (!Irp)
        return;
    InFlightPower = NULL;
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    free(Irp);
}

static VOID TestQueue(VOID)
{
    PIRP First, Second, Third, Cancel, Down, Power, Surprise;
    ULONG Before;

    SCSI_REQUEST_BLOCK Flush = {0};

    DelayPower = TRUE;
    ChangePower(PowerDeviceD3);
    AnswerPower(STATUS_SUCCESS);
    Flush.Function = SRB_FUNCTION_FLUSH;
    Before = HostCompletedIrps;
    HOST_CHECK(Send(&PdoObject, IRP_MJ_SCSI, 0, &Flush, sizeof(Flush)) == STATUS_PENDING);
    HOST_CHECK(HostCompletedIrps == Before && Fdo.IrpPendingCount == 1 && !Current);
    ChangePower(PowerDeviceD0);
    AnswerPower(STATUS_SUCCESS);
    HOST_CHECK(HostCompletedIrps == Before + 2 && Flush.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(!Fdo.IrpPendingCount && !Current);
    Submit(0);
    Before = Queued;
    Down = ChangePower(PowerDeviceD3);
    HOST_CHECK(!InFlightPower);
    First = Submit(0);
    Cancel = Submit(0);
    HOST_CHECK(IoCancelIrp(Cancel) && Cancel->IoStatus.Status == STATUS_CANCELLED);
    HOST_CHECK(!IoCancelIrp(Cancel));
    Power = Submit(SCSIOP_SYNCHRONIZE_CACHE);
    FinishPacket();
    HOST_CHECK(Current == Power && !InFlightPower);
    FinishPacket();
    HOST_CHECK(!Current);
    HostRunWorkItems();
    HOST_CHECK(InFlightPower == Down && !Current);
    Second = Submit(0);
    AnswerPower(STATUS_SUCCESS);
    ChangePower(PowerDeviceD3);
    AnswerPower(STATUS_SUCCESS);
    Third = Submit(0);
    ChangePower(PowerDeviceD0);
    Cancel = Submit(0);
    HOST_CHECK(Queued == Before + 1 && !Fdo.RequestTimerIrp && !Current);
    HOST_CHECK(IoCancelIrp(Cancel) && Cancel->IoStatus.Status == STATUS_CANCELLED);
    AnswerPower(STATUS_SUCCESS);
    HOST_CHECK(Current == First);
    FinishPacket();
    HOST_CHECK(Current == Second);
    FinishPacket();
    HOST_CHECK(Current == Third);
    FinishPacket();
    HOST_CHECK(!Current && !Fdo.IrpPendingCount);
    ChangePower(PowerDeviceD3);
    AnswerPower(STATUS_SUCCESS);
    First = Submit(0);
    ChangePower(PowerDeviceD0);
    AnswerPower(STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(First->IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED && !Fdo.IrpPendingCount);
    ChangePower(PowerDeviceD0);
    AnswerPower(STATUS_SUCCESS);
    ChangePower(PowerDeviceD3);
    AnswerPower(STATUS_SUCCESS);
    First = Submit(0);
    Second = Submit(0);
    Surprise = HostAllocateIrp(2);
    IoGetCurrentIrpStackLocation(Surprise)->MajorFunction = IRP_MJ_PNP;
    IoGetCurrentIrpStackLocation(Surprise)->MinorFunction = IRP_MN_SURPRISE_REMOVAL;
    Before = HostCompletedIrps;
    USBSTOR_FdoHandlePnp(&FdoObject, Surprise);
    HOST_CHECK(HostCompletedIrps == Before + 3 && !Fdo.IrpPendingCount && !Current);
    HOST_CHECK(First->IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED && Second->IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED);
    HOST_CHECK(!Assertions);
}

static NTSTATUS NTAPI BusPower(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_SUCCESS;

    if (Stack->MajorFunction == IRP_MJ_POWER && Stack->Parameters.Power.Type == DevicePowerState)
    {
        DeviceCalls++;
        HOST_CHECK_MSG(!(Device->Flags & DO_POWER_PAGABLE) || KeGetCurrentIrql() == PASSIVE_LEVEL,
                       "a pageable driver got device state D%u at IRQL %u",
                       Stack->Parameters.Power.State.DeviceState - PowerDeviceD0, KeGetCurrentIrql());
        HOST_CHECK(Stack->Parameters.Power.State.DeviceState == ExpectedPower.DeviceState);
        if (DelayPower)
        {
            HOST_CHECK(!InFlightPower);
            InFlightPower = Irp;
            IoMarkIrpPending(Irp);
            return STATUS_PENDING;
        }
        Status = DeviceAnswer;
        if (NT_SUCCESS(Status))
            Powered = ExpectedPower.DeviceState == PowerDeviceD0;
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT Device, UCHAR Minor, POWER_STATE State, PREQUEST_POWER_COMPLETE Done,
                                 PVOID Context, PIRP *Out)
{
    PIRP Irp;
    PIO_STACK_LOCATION Stack;
    ULONG Before = HostCompletedIrps;

    PowerRequests++;
    HOST_CHECK(Device == &FdoObject && Minor == IRP_MN_SET_POWER && !Out);
    HOST_CHECK(State.DeviceState == ExpectedPower.DeviceState && Done);
    if (DeviceAnswer == STATUS_INSUFFICIENT_RESOURCES)
        return DeviceAnswer;
    Irp = HostAllocateIrp(2);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = Device;
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = Minor;
    Stack->Parameters.Power.Type = DevicePowerState;
    Stack->Parameters.Power.State = State;
    if (DeviceAnswer == STATUS_DELETE_PENDING)
        Fdo.Flags |= USBSTOR_FDO_FLAGS_DEVICE_GONE;
    USBSTOR_DispatchPower(Device, Irp);
    HOST_CHECK(HostCompletedIrps == Before + 1 && Irp->IoStatus.Status == DeviceAnswer);
    Done(Device, Minor, State, Context, &Irp->IoStatus);
    free(Irp);
    return STATUS_PENDING;
}

static VOID SendPower(SYSTEM_POWER_STATE State, NTSTATUS Answer)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Before = HostCompletedIrps, Waits = HostWaitCalls;
    BOOLEAN Sent = Answer != STATUS_INSUFFICIENT_RESOURCES;

    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = State;
    Stack->DeviceObject = &FdoObject;
    ExpectedPower.DeviceState = State == PowerSystemWorking ? PowerDeviceD0 : PowerDeviceD3;
    PowerRequests = DeviceCalls = 0;
    DeviceAnswer = Answer;
    HOST_CHECK(USBSTOR_DispatchPower(&FdoObject, Irp) == STATUS_PENDING);
    HOST_CHECK(PowerRequests == 1 && DeviceCalls == (Sent && Answer != STATUS_DELETE_PENDING));
    HOST_CHECK(Irp->IoStatus.Status == STATUS_SUCCESS && HostCompletedIrps == Before + 1 + Sent);
    HOST_CHECK(HostWaitCalls == Waits);
    free(Irp);
}

static VOID TestAdapterPower(VOID)
{
    static DRIVER_OBJECT Bus;
    static DEVICE_OBJECT Lower;
    KIRQL Old;

    Bus.MajorFunction[IRP_MJ_POWER] = BusPower;
    Lower.DriverObject = &Bus;
    Fdo.LowerDeviceObject = &Lower;
    Bus.MajorFunction[IRP_MJ_PNP] = BusPower;
    KeRaiseIrql(DISPATCH_LEVEL, &Old);
    SendPower(PowerSystemSleeping3, STATUS_SUCCESS);
    HOST_CHECK(!Powered);
    SendPower(PowerSystemWorking, STATUS_INSUFFICIENT_RESOURCES);
    SendPower(PowerSystemWorking, STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(!Powered);
    SendPower(PowerSystemWorking, STATUS_SUCCESS);
    HOST_CHECK(Powered && !Fdo.IrpPendingCount);
    SendPower(PowerSystemHibernate, STATUS_DELETE_PENDING);
    HOST_CHECK(Powered && !Assertions);
    KeLowerIrql(Old);
    Fdo.Flags = 0;
    TestQueue();
    HOST_CHECK(!HostRunWorkItems());
    Fdo.Removing = Fdo.Suspended = Fdo.PowerFailed = FALSE;
    USBSTOR_QueueInitialize(&Fdo);
    Current = InFlightPower = NULL;
    Lower.Flags = DO_POWER_PAGABLE;
    Fdo.PowerWorkItem = IoAllocateWorkItem(&FdoObject);
    TestQueue();
    HOST_CHECK(!HostRunWorkItems());
    IoFreeWorkItem(Fdo.PowerWorkItem);
}

static VOID TestAddAndRemove(ULONG Pageable)
{
    static DRIVER_OBJECT Driver, Bus;
    static DEVICE_OBJECT Parent;
    PDEVICE_OBJECT Device;
    PIRP Irp;
    NTSTATUS Status;
    ULONG Live = HostPoolAllocations - HostPoolFrees;
    LONG Fail;

    Bus.MajorFunction[IRP_MJ_PNP] = BusPower;
    Parent.DriverObject = &Bus;
    Parent.StackSize = 1;
    Parent.Flags = Pageable;
    for (Fail = 0; ; Fail++)
    {
        HOST_CHECK(Fail < 16);
        HostPoolFailAfter = Fail;
        Status = USBSTOR_AddDevice(&Driver, &Parent);
        if (NT_SUCCESS(Status))
            break;
        HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES && !Parent.AttachedDevice, "allocation %d: status %#x", (int)Fail, (unsigned)Status);
        HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Live, "allocation %d leaks", (int)Fail);
    }
    HostPoolFailAfter = -1;
    Device = Parent.AttachedDevice;
    HOST_CHECK_MSG((Device->Flags & DO_POWER_PAGABLE) == Pageable, "flags %#x above a bus device with %#x", (unsigned)Device->Flags, (unsigned)Pageable);
    HOST_CHECK(Device->Flags & DO_BUFFERED_IO);

    Irp = HostAllocateIrp(2);
    IoGetCurrentIrpStackLocation(Irp)->MajorFunction = IRP_MJ_PNP;
    IoGetCurrentIrpStackLocation(Irp)->MinorFunction = IRP_MN_REMOVE_DEVICE;
    IoGetCurrentIrpStackLocation(Irp)->DeviceObject = Device;
    HOST_CHECK(USBSTOR_FdoHandlePnp(Device, Irp) == STATUS_SUCCESS && !Parent.AttachedDevice);
    free(Irp);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Live, "%u allocations left after the removal", (unsigned)(HostPoolAllocations - HostPoolFrees - Live));
}

int main(void)
{
    static const ULONG DiskCodes[] = { IOCTL_SCSI_PASS_THROUGH, IOCTL_SCSI_PASS_THROUGH_DIRECT, IOCTL_SCSI_GET_INQUIRY_DATA, IOCTL_SCSI_GET_ADDRESS };
    static const UCHAR Functions[] = { SRB_FUNCTION_EXECUTE_SCSI, SRB_FUNCTION_CLAIM_DEVICE, SRB_FUNCTION_RELEASE_DEVICE, SRB_FUNCTION_RELEASE_QUEUE, SRB_FUNCTION_FLUSH };
    union { UCHAR Bytes[512]; STORAGE_PROPERTY_QUERY Query; SCSI_REQUEST_BLOCK Srb; } Buffer;
    static FDO_DEVICE_EXTENSION Before;
    ULONG i;
    NTSTATUS Status;

    FdoObject.DeviceExtension = &Fdo;
    Fdo.Common.IsFDO = TRUE;
    Fdo.FunctionalDeviceObject = &FdoObject;
    Fdo.MaxTransferLength = USBSTOR_USB2_MAX_TRANSFER_LENGTH;
    PdoObject.DeviceExtension = &Pdo;
    Pdo.LowerDeviceObject = &FdoObject;
    IoInitializeRemoveLock(&Pdo.RemoveLock, USB_STOR_TAG, 0, 0);
    Before = Fdo;

    for (i = 0; i < RTL_NUMBER_OF(DiskCodes); i++)
    {
        memset(&Buffer, 0, sizeof(Buffer));
        Status = Send(&FdoObject, IRP_MJ_DEVICE_CONTROL, DiskCodes[i], &Buffer, sizeof(Buffer));
        HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_REQUEST, "code %#x on the adapter: status %#x", (unsigned)DiskCodes[i], (unsigned)Status);
        HOST_CHECK(Information == 0);
        Status = Send(&PdoObject, IRP_MJ_DEVICE_CONTROL, DiskCodes[i], &Buffer, sizeof(Buffer));
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "code %#x on the disk: status %#x", (unsigned)DiskCodes[i], (unsigned)Status);
    }
    HOST_CHECK_MSG(PassThroughs == 2, "%u pass-through requests ran", (unsigned)PassThroughs);

    memset(&Buffer, 0, sizeof(Buffer));
    Buffer.Query.PropertyId = StorageDeviceProperty;
    Status = Send(&FdoObject, IRP_MJ_DEVICE_CONTROL, IOCTL_STORAGE_QUERY_PROPERTY, &Buffer, sizeof(Buffer));
    HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_REQUEST, "device property on the adapter: status %#x", (unsigned)Status);
    memset(&Buffer, 0, sizeof(Buffer));
    Buffer.Query.PropertyId = StorageAdapterProperty;
    Status = Send(&FdoObject, IRP_MJ_DEVICE_CONTROL, IOCTL_STORAGE_QUERY_PROPERTY, &Buffer, sizeof(Buffer));
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "adapter property on the adapter: status %#x", (unsigned)Status);

    for (i = 0; i < RTL_NUMBER_OF(Functions); i++)
    {
        memset(&Buffer, 0, sizeof(Buffer));
        Buffer.Srb.Length = sizeof(Buffer.Srb);
        Buffer.Srb.Function = Functions[i];
        Status = Send(&FdoObject, IRP_MJ_SCSI, 0, &Buffer, 0);
        HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_REQUEST, "SRB function %u on the adapter: status %#x", Functions[i], (unsigned)Status);
    }
    HOST_CHECK_MSG(Queued == 0, "%u requests were queued", (unsigned)Queued);

    memset(&Buffer, 0, sizeof(Buffer));
    Buffer.Srb.Function = SRB_FUNCTION_EXECUTE_SCSI;
    Buffer.Srb.SrbFlags = SRB_FLAGS_NO_DATA_TRANSFER;
    HOST_CHECK(memcmp(&Fdo, &Before, sizeof(Fdo)) == 0);
    USBSTOR_QueueInitialize(&Fdo);
    KeInitializeDeviceQueue(&FdoObject.DeviceQueue);
    Status = Send(&PdoObject, IRP_MJ_SCSI, 0, &Buffer, 0);
    HOST_CHECK_MSG(Status == STATUS_PENDING && Queued == 1, "command on the disk: status %#x, %u queued", (unsigned)Status, (unsigned)Queued);

    FinishPacket();
    HOST_CHECK_MSG(Assertions == 0, "%u assertions failed", (unsigned)Assertions);
    TestAdapterPower();
    TestAddAndRemove(0);
    TestAddAndRemove(DO_POWER_PAGABLE);
    HOST_CHECK(!Assertions);
    return HOST_CHECK_DONE();
}
