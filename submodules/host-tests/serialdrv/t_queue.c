/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Forced cancellation and timer interleavings on serial queues
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <ntifs.h>
#include <hostrt.h>

static unsigned Checks;

static void
Check(int Result, int Line)
{
    ++Checks;
    if (!Result)
    {
        fprintf(stderr, "queue failure on line %d\n", Line);
        exit(1);
    }
}

BOOLEAN FASTCALL
KeTestSpinLock(PKSPIN_LOCK Lock)
{
    return !__atomic_load_n(Lock, __ATOMIC_RELAXED);
}

#define CHECK(X) Check(!!(X), __LINE__)
#undef READ_PORT_UCHAR
#undef WRITE_PORT_UCHAR
#define READ_PORT_UCHAR(p) (*(p))
#define WRITE_PORT_UCHAR(p,v) (*(p) = (v))
#include "drivers/serial/serial/engine.c"
#include "drivers/serial/serial/queue.c"
#include "drivers/serial/serial/control.c"

static SERIAL_PORT Port;
static FILE_OBJECT File;
static UCHAR Registers[8], Ring[8];

static PIRP
Request(UCHAR Major, PUCHAR Buffer, ULONG Size, BOOLEAN Cancel)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;

    CHECK(Irp);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = Major;
    Stack->FileObject = &File;
    Stack->Parameters.Read.Length = Size;
    Irp->AssociatedIrp.SystemBuffer = Buffer;
    Irp->Cancel = Cancel;
    CHECK(IoAcquireRemoveLock(&Port.Remove, Irp) == STATUS_SUCCESS);
    CHECK(SerialQueue(&Port, Irp, Major == IRP_MJ_READ ? PortRead : PortWrite) == STATUS_PENDING);
    return Irp;
}

static VOID
Run(void)
{
    unsigned Count = 0;

    while (Port.Work.DpcData)
    {
        CHECK(++Count < 10);
        HostRunDpc(&Port.Work);
    }
}

static VOID
Finish(PIRP Irp, NTSTATUS Expected, ULONG Size)
{
    CHECK(!Irp->CancelRoutine);
    CHECK(Irp->IoStatus.Status == Expected);
    CHECK(Irp->IoStatus.Information == Size);
    IoFreeIrp(Irp);
}

static PIRP
ControlRequest(ULONG Code, PVOID Buffer, ULONG In, ULONG Out)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;

    CHECK(Irp);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->FileObject = &File;
    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    Stack->Parameters.DeviceIoControl.InputBufferLength = In;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = Out;
    Irp->AssociatedIrp.SystemBuffer = Buffer;
    CHECK(IoAcquireRemoveLock(&Port.Remove, Irp) == STATUS_SUCCESS);
    return Irp;
}

static NTSTATUS
Control(ULONG Code, PVOID Buffer, ULONG In, ULONG Out, BOOLEAN FailAllocation)
{
    PIRP Irp = ControlRequest(Code, Buffer, In, Out);
    NTSTATUS Status;

    if (FailAllocation)
        HostPoolFailAfter = 0;
    Status = SerialControl(&Port, Irp);
    HostPoolFailAfter = -1;
    CHECK(Status == Irp->IoStatus.Status);
    CHECK(!Irp->IoStatus.Information);
    IoFreeIrp(Irp);
    return Status;
}

static VOID
CheckCounter(void)
{
    SERIAL_XOFF_COUNTER Counter = {0, 1, 19};
    PIRP Irp = ControlRequest(IOCTL_SERIAL_XOFF_COUNTER, &Counter, sizeof(Counter), 0);

    CHECK(SerialControl(&Port, Irp) == STATUS_PENDING);
    Run();
    CHECK(Port.Engine.Remaining == 1);
    ++Port.Engine.Received;
    Port.Engine.Paused = FALSE;
    SerialTransmit(&Port.Engine);
    CHECK(Registers[0] == 19);
    KeInsertQueueDpc(&Port.Work, NULL, NULL);
    Run();
    CHECK(Irp->IoStatus.Status == STATUS_PENDING);
    ++Port.Engine.Received;
    KeInsertQueueDpc(&Port.Work, NULL, NULL);
    Run();
    Finish(Irp, STATUS_SUCCESS, 0);
}

static VOID
CheckWait(void)
{
    ULONG Mask = SERIAL_EV_CTS;
    ULONG Flags = MAXULONG, Other = MAXULONG;
    PIRP First, Next;

    CHECK(Control(IOCTL_SERIAL_SET_WAIT_MASK, &Mask, sizeof(Mask), 0, FALSE) == STATUS_SUCCESS);
    First = ControlRequest(IOCTL_SERIAL_WAIT_ON_MASK, &Flags, 0, sizeof(Flags));
    Next = ControlRequest(IOCTL_SERIAL_WAIT_ON_MASK, &Other, 0, sizeof(Other));
    CHECK(SerialControl(&Port, First) == STATUS_PENDING);
    CHECK(SerialControl(&Port, Next) == STATUS_PENDING);
    Run();
    Finish(Next, STATUS_INVALID_PARAMETER, 0);
    CHECK(Other == MAXULONG && Flags == MAXULONG && First->IoStatus.Status == STATUS_PENDING);
    Registers[6] = 0x11;
    SerialModemChange(&Port.Engine);
    KeInsertQueueDpc(&Port.Work, NULL, NULL);
    Run();
    Finish(First, STATUS_SUCCESS, sizeof(Flags));
    CHECK(Flags == Mask && !Port.Engine.Events);
    First = ControlRequest(IOCTL_SERIAL_WAIT_ON_MASK, &Flags, 0, sizeof(Flags));
    CHECK(SerialControl(&Port, First) == STATUS_PENDING);
    Run();
    CHECK(IoCancelIrp(First));
    Run();
    Finish(First, STATUS_CANCELLED, 0);
    CHECK(Flags == Mask);
    First = ControlRequest(IOCTL_SERIAL_WAIT_ON_MASK, &Flags, 0, sizeof(Flags));
    CHECK(SerialControl(&Port, First) == STATUS_PENDING);
    Mask = 0;
    CHECK(Control(IOCTL_SERIAL_SET_WAIT_MASK, &Mask, sizeof(Mask), 0, FALSE) == STATUS_SUCCESS);
    Run();
    Finish(First, STATUS_SUCCESS, sizeof(Flags));
    CHECK(!Flags && !Port.Engine.Mask);
}

static VOID
CheckControls(void)
{
    ULONG Value = 0;
    UCHAR Byte;
    SERIAL_QUEUE_SIZE Sizes = {16, 0};
    SERIAL_RING *Rx = &Port.Engine.Rx;
    PUCHAR Initial;
    ULONG Before = HostPoolAllocations - HostPoolFrees;

    CHECK(Control(IOCTL_SERIAL_SET_BAUD_RATE, &Value, 3, 0, FALSE) == STATUS_BUFFER_TOO_SMALL);
    CHECK(Control(IOCTL_SERIAL_SET_MODEM_CONTROL, &Value, 3, 0, FALSE) == STATUS_BUFFER_TOO_SMALL);
    CHECK(Control(IOCTL_SERIAL_SET_FIFO_CONTROL, &Value, 3, 0, FALSE) == STATUS_BUFFER_TOO_SMALL);
    CHECK(Control(IOCTL_SERIAL_WAIT_ON_MASK, &Value, 0, 3, FALSE) == STATUS_BUFFER_TOO_SMALL);
    Initial = ExAllocatePoolWithTag(NonPagedPoolNx, Rx->Size, PORT_TAG);
    CHECK(Initial);
    Rx->Data = Initial;
    Rx->Head = Rx->Size - 1;
    CHECK(SerialPush(Rx, 'a'));
    CHECK(SerialPush(Rx, 'b'));
    CHECK(Control(IOCTL_SERIAL_SET_QUEUE_SIZE, &Sizes, sizeof(Sizes), 0, TRUE) == STATUS_INSUFFICIENT_RESOURCES);
    CHECK(Rx->Count == 2 && Rx->Size == 8 && Rx->Data == Initial);
    CHECK(Control(IOCTL_SERIAL_SET_QUEUE_SIZE, &Sizes, sizeof(Sizes), 0, FALSE) == STATUS_SUCCESS);
    CHECK(Rx->Count == 2 && Rx->Size == 16 && !Rx->Head);
    CHECK(SerialPop(Rx, &Byte) && Byte == 'a');
    CHECK(SerialPop(Rx, &Byte) && Byte == 'b');
    ExFreePoolWithTag(Rx->Data, PORT_TAG);
    CHECK(HostPoolAllocations - HostPoolFrees == Before);
}

int main(void)
{
    PIRP First, Next;
    UCHAR A[3] = {0}, B[3] = {0};
    KIRQL Irql;
    PDRIVER_CANCEL Cancel;

    HostSetInterruptTime(100);
    IoInitializeRemoveLock(&Port.Remove, 0, 0, 0);
    SerialInitQueue(&Port);
    Port.Owner = &File;
    Port.Started = TRUE;
    Port.Irql = HIGH_LEVEL;
    Port.Interrupt = (PKINTERRUPT)&Port;
    Port.Engine.Enabled = TRUE;
    Port.Engine.Registers.Base = Registers;
    Port.Engine.Rx.Data = Ring;
    Port.Engine.Rx.Size = sizeof(Ring);
    Port.Timeouts.ReadIntervalTimeout = MAXULONG;
    Port.Timeouts.ReadTotalTimeoutMultiplier = MAXULONG;
    Port.Timeouts.ReadTotalTimeoutConstant = 10;
    First = Request(IRP_MJ_READ, A, sizeof(A), TRUE);
    Run();
    Finish(First, STATUS_CANCELLED, 0);
    First = Request(IRP_MJ_READ, A, sizeof(A), FALSE);
    Next = Request(IRP_MJ_READ, B, sizeof(B), FALSE);
    Run();
    CHECK(HostTimerSet(&Port.Timer));
    CHECK((LONGLONG)Port.Timer.DueTime.QuadPart == -100000);
    HostSetInterruptTime(100100);
    HostExpireTimer(&Port.Timer);
    CHECK(IoCancelIrp(First));
    Run();
    Finish(First, STATUS_CANCELLED, 0);
    CHECK(Next->IoStatus.Status == STATUS_PENDING);
    CHECK(SerialPush(&Port.Engine.Rx, 0xa5));
    KeInsertQueueDpc(&Port.Work, NULL, NULL);
    Run();
    Finish(Next, STATUS_SUCCESS, 1);
    CHECK(B[0] == 0xa5);
    CHECK(!HostTimerSet(&Port.Timer));
    First = Request(IRP_MJ_READ, A, sizeof(A), FALSE);
    Run();
    HostSetInterruptTime(200100);
    HostExpireTimer(&Port.Timer);
    Run();
    Finish(First, STATUS_TIMEOUT, 0);
    Port.Timeouts.ReadIntervalTimeout = 2;
    Port.Timeouts.ReadTotalTimeoutMultiplier = 0;
    CHECK(SerialPush(&Port.Engine.Rx, 0x71));
    First = Request(IRP_MJ_READ, A, sizeof(A), FALSE);
    Run();
    CHECK((LONGLONG)Port.Timer.DueTime.QuadPart == -20000);
    HostSetInterruptTime(220100);
    HostExpireTimer(&Port.Timer);
    Run();
    Finish(First, STATUS_TIMEOUT, 1);
    CHECK(A[0] == 0x71);
    Port.Engine.Paused = TRUE;
    Port.Timeouts.WriteTotalTimeoutMultiplier = 2;
    First = Request(IRP_MJ_WRITE, A, sizeof(A), FALSE);
    Next = Request(IRP_MJ_WRITE, B, sizeof(B), FALSE);
    Run();
    CHECK(Port.Engine.Tx == A);
    CHECK((LONGLONG)Port.Timer.DueTime.QuadPart == -60000);
    First->Cancel = TRUE;
    Cancel = IoSetCancelRoutine(First, NULL);
    CHECK(Cancel);
    HostSetInterruptTime(280100);
    HostExpireTimer(&Port.Timer);
    Run();
    CHECK(Next->IoStatus.Status == STATUS_PENDING);
    IoAcquireCancelSpinLock(&Irql);
    First->CancelIrql = Irql;
    Cancel(NULL, First);
    Run();
    Finish(First, STATUS_CANCELLED, 0);
    CHECK(Port.Engine.Tx == B);
    HostSetInterruptTime(340100);
    HostExpireTimer(&Port.Timer);
    Run();
    Finish(Next, STATUS_TIMEOUT, 0);
    CHECK(!Port.Engine.Tx && !Port.Engine.Remaining);
    CHECK(!HostTimerSet(&Port.Timer));
    CHECK(Port.Remove.Common.IoCount == 1);
    CHECK(HostCompletedIrps == 7);
    CheckCounter();
    CheckWait();
    CheckControls();
    CHECK(Port.Remove.Common.IoCount == 1);
    CHECK(!HostDelayCalls && !HostWaitCalls);
    printf("serial.queue %u checks, 0 failures\n", Checks);
    return 0;
}
