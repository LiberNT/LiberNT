/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     PS/2 controller port lifecycle tests
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "drivers/input/i8042prt/readwrite.c"
#include "drivers/input/i8042prt/packet.c"
#include "drivers/input/i8042prt/sync_core.c"
#include <hostrt.h>
#include <stdarg.h>

static UCHAR ControlPort, DataPort;
static ULONG Interrupts[2];
#define FIRST_INTERRUPT ((PKINTERRUPT)&Interrupts[0])
#define SECOND_INTERRUPT ((PKINTERRUPT)&Interrupts[1])
static DEVICE_OBJECT Device8042;
static struct { UCHAR Value; int Mouse; } Queue[8];
static unsigned Head, Count, Writes, Stalls, LockDepth, LockCalls, UnlockCalls;
static int Busy, MouseDisabled, TimerLockHeld, InjectAckDuringTimerRead;
static KSPIN_LOCK *TableLock;
static int TableLockHeld;
static PKINTERRUPT AcquiredInterrupt;
static ULONGLONG Clock, Arrival;
static PORT_DEVICE_EXTENSION *ActiveController;
static IRP FirstIrp, NextIrp;
static unsigned Completions, Starts, CancelCalls;
static NTSTATUS ExpectedStatus;
static UCHAR Typematic[2] = { 0xf3, 0x20 };
static unsigned TestErrors, TestErrorValue;

/* An error report counts, and keeps its last argument for the test to check */
ULONG vDbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, va_list Arguments)
{
    (void)ComponentId;
    (void)Format;
    if (Level == DPFLTR_ERROR_LEVEL)
    {
        (void)va_arg(Arguments, PCSTR);
        (void)va_arg(Arguments, int);
        TestErrorValue = va_arg(Arguments, unsigned);
        TestErrors++;
    }
    return STATUS_SUCCESS;
}

VOID IofCompleteRequest(PIRP Irp, CCHAR Increment)
{
    HOST_CHECK(Irp == &FirstIrp && Increment == IO_NO_INCREMENT);
    HOST_CHECK(!TimerLockHeld && !LockDepth);
    HOST_CHECK(Irp->IoStatus.Status == ExpectedStatus);
    Completions++;
}

VOID IoStartNextPacket(PDEVICE_OBJECT Device, BOOLEAN Cancelable)
{
    HOST_CHECK(Device == &Device8042 && !Cancelable && Completions == 1);
    HOST_CHECK(!TimerLockHeld && !LockDepth);
    Starts++;
    ActiveController->CurrentIrp = &NextIrp;
    ActiveController->CurrentIrpDevice = Device;
}

UCHAR READ_PORT_UCHAR(PUCHAR Port)
{
    if (Port == &ControlPort)
        return (Busy ? KBD_IBF : 0) | (Count && Clock >= Arrival ? KBD_OBF | (Queue[Head].Mouse ? MOU_OBF : 0) : 0);
    HOST_CHECK(Port == &DataPort && Count);
    Count--;
    return Queue[Head++].Value;
}

VOID WRITE_PORT_UCHAR(PUCHAR Port, UCHAR Value)
{
    HOST_CHECK(Port == &ControlPort && Value == MOUSE_DISAB);
    Writes++;
    MouseDisabled = 1;
}

BOOLEAN KeCancelTimer(PKTIMER Timer)
{
    BOOLEAN Armed = Timer->Header.Inserted;
    HOST_CHECK(TimerLockHeld && !LockDepth && HostIrql == DISPATCH_LEVEL);
    Timer->Header.Inserted = FALSE;
    CancelCalls++;
    return Armed;
}

BOOLEAN KeReadStateTimer(PKTIMER Timer)
{
    BOOLEAN Signaled = Timer->Header.SignalState != 0;
    HOST_CHECK(HostIrql <= DISPATCH_LEVEL);
    if (InjectAckDuringTimerRead)
    {
        KIRQL OldIrql;
        HOST_CHECK(TimerLockHeld && !LockDepth && ActiveController);
        InjectAckDuringTimerRead = 0;
        OldIrql = KeAcquireInterruptSpinLock(ActiveController->HighestDIRQLInterrupt);
        ActiveController->Packet.State = Idle;
        ActiveController->PacketComplete = TRUE;
        ActiveController->PacketResult = STATUS_SUCCESS;
        KeReleaseInterruptSpinLock(ActiveController->HighestDIRQLInterrupt, OldIrql);
    }
    return Signaled;
}

VOID KeStallExecutionProcessor(ULONG Time)
{
    HOST_CHECK(Time == 50);
    Stalls++;
    Clock += Time * 10;
    HostSetInterruptTime(Clock);
}

static VOID RunTimeoutDpc(PPORT_DEVICE_EXTENSION Extension)
{
    TableLock = &Extension->InterruptObjectLock;
    HostIrql = DISPATCH_LEVEL;
    i8042PacketTimeoutDpc(&Extension->PacketTimeoutDpc, Extension, NULL, NULL);
    HostIrql = PASSIVE_LEVEL;
    TableLock = NULL;
}

KIRQL KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK Lock)
{
    KIRQL OldIrql = HostIrql;

    HOST_CHECK(!TableLockHeld && !LockDepth && HostIrql <= DISPATCH_LEVEL);
    if (Lock == TableLock)
        TableLockHeld = 1;
    else
    {
        HOST_CHECK(!TimerLockHeld);
        TimerLockHeld = 1;
    }
    HostIrql = DISPATCH_LEVEL;
    return OldIrql;
}

VOID KeReleaseSpinLock(PKSPIN_LOCK Lock, KIRQL OldIrql)
{
    HOST_CHECK(!LockDepth && HostIrql == DISPATCH_LEVEL);
    if (Lock == TableLock)
    {
        HOST_CHECK(TableLockHeld);
        TableLockHeld = 0;
    }
    else
    {
        HOST_CHECK(TimerLockHeld && !TableLockHeld);
        TimerLockHeld = 0;
    }
    HostIrql = OldIrql;
}

KIRQL KeAcquireInterruptSpinLock(PKINTERRUPT Interrupt)
{
    KIRQL OldIrql = HostIrql;
    HOST_CHECK(Interrupt && LockDepth == 0);
    AcquiredInterrupt = Interrupt;
    LockDepth++;
    LockCalls++;
    HostIrql = DISPATCH_LEVEL + 1;
    return OldIrql;
}

VOID KeReleaseInterruptSpinLock(PKINTERRUPT Interrupt, KIRQL OldIrql)
{
    HOST_CHECK(Interrupt == AcquiredInterrupt && HostIrql > DISPATCH_LEVEL && LockDepth == 1);
    LockDepth--;
    UnlockCalls++;
    HostIrql = OldIrql;
}

static PORT_DEVICE_EXTENSION NewController(void)
{
    PORT_DEVICE_EXTENSION Device;
    memset(&Device, 0, sizeof(Device));
    Head = Count = Writes = Stalls = LockDepth = LockCalls = UnlockCalls = 0;
    Busy = MouseDisabled = TimerLockHeld = InjectAckDuringTimerRead = 0;
    HostIrql = PASSIVE_LEVEL;
    Clock = Arrival = 0;
    HostSetInterruptTime(0);
    Completions = Starts = CancelCalls = TestErrors = TestErrorValue = 0;
    Device.DataPort = &DataPort;
    Device.ControlPort = &ControlPort;
    Device.Settings.PollingIterations = 3;
    Device.HighestDIRQLInterrupt = FIRST_INTERRUPT;
    return Device;
}

static void TestInterruptHandoff(void)
{
    PORT_DEVICE_EXTENSION Device = NewController();
    I8042_INTERRUPT_LOCK Lock;
    PKINTERRUPT Current = FIRST_INTERRUPT, Other = SECOND_INTERRUPT;

    Device.Flags = 3;
    TableLock = &Device.InterruptObjectLock;
    HOST_CHECK(i8042AcquireInterrupt(&Device, &Lock));
    HOST_CHECK(TableLockHeld && AcquiredInterrupt == Current);
    i8042ReleaseInterrupt(&Device, &Lock);
    HOST_CHECK(!TableLockHeld && !LockDepth && HostIrql == PASSIVE_LEVEL);

    HOST_CHECK(i8042UnpublishInterrupt(&Device, &Current, Other, 1) == FIRST_INTERRUPT);
    HOST_CHECK(!Current && Device.Flags == 2);
    HOST_CHECK(i8042AcquireInterrupt(&Device, &Lock));
    HOST_CHECK(TableLockHeld && AcquiredInterrupt == Other);
    i8042ReleaseInterrupt(&Device, &Lock);
    HOST_CHECK(i8042UnpublishInterrupt(&Device, &Other, NULL, 2) == SECOND_INTERRUPT);
    HOST_CHECK(!Other && Device.Flags == 0);
    HOST_CHECK(!i8042AcquireInterrupt(&Device, &Lock));
    HOST_CHECK(!TableLockHeld && !LockDepth && HostIrql == PASSIVE_LEVEL);
    TableLock = NULL;
}

int main(void)
{
    PORT_DEVICE_EXTENSION Device = NewController();
    UCHAR Value, PortStatus, InvalidCommand = 0xab;
    TestInterruptHandoff();
    Device = NewController();
    Busy = 1;
    HOST_CHECK(!i8042Write(&Device, Device.ControlPort, MOUSE_DISAB));
    HOST_CHECK(Writes == 0 && Stalls == 3);
    Busy = 0;
    HOST_CHECK(i8042Write(&Device, Device.ControlPort, MOUSE_DISAB));
    HOST_CHECK(Writes == 1);
    Device = NewController();
    Queue[0].Mouse = 1; Queue[0].Value = 0x08;
    Queue[1].Mouse = 0; Queue[1].Value = 0x1e;
    Count = 2;
    Value = 0x55;
    HOST_CHECK(i8042ReadDeviceData(&Device, FALSE, &Value, &PortStatus) == STATUS_NOT_FOUND);
    HOST_CHECK(Count == 2 && Head == 0 && Value == 0x55 && PortStatus == (KBD_OBF | MOU_OBF));
    HOST_CHECK(i8042ReadDeviceData(&Device, TRUE, &Value, &PortStatus) == STATUS_SUCCESS);
    HOST_CHECK(Value == 0x08 && Count == 1 && Head == 1);
    HOST_CHECK(i8042ReadDeviceData(&Device, TRUE, &Value, &PortStatus) == STATUS_NOT_FOUND);
    HOST_CHECK(Count == 1 && Head == 1 && PortStatus == KBD_OBF);
    HOST_CHECK(i8042ReadDeviceData(&Device, FALSE, &Value, &PortStatus) == STATUS_SUCCESS);
    HOST_CHECK(Value == 0x1e && Count == 0);

    Device = NewController();
    Queue[0].Mouse = 1; Queue[0].Value = 0xfa;
    Count = 1;
    HOST_CHECK(i8042ReadDataWait(&Device, &Value) == STATUS_SUCCESS && Value == 0xfa && Count == 0);

    Device = NewController();
    Queue[0].Mouse = 1; Queue[0].Value = 0xfa;
    Queue[1].Mouse = 1; Queue[1].Value = 0xaa;
    Queue[2].Mouse = 0; Queue[2].Value = 0xfa;
    Count = 3;
    HOST_CHECK(i8042QuiesceMouse(&Device));
    HOST_CHECK(MouseDisabled && Count == 1 && Head == 2 && Queue[Head].Value == 0xfa);
    HOST_CHECK(LockCalls == 1 && UnlockCalls == 1 && LockDepth == 0);

    Device = NewController();
    Device.HighestDIRQLInterrupt = NULL;
    Queue[0].Mouse = 0; Queue[0].Value = 0x1e;
    Count = 1;
    HOST_CHECK(i8042QuiesceMouse(&Device));
    HOST_CHECK(MouseDisabled && Count == 1 && Head == 0 && LockCalls == 0);

    Device = NewController();
    Device.Settings.PollingIterations = 1;
    Queue[0].Mouse = 1; Queue[1].Mouse = 1;
    Count = 2;
    HOST_CHECK(!i8042QuiesceMouse(&Device));
    HOST_CHECK(MouseDisabled && Count == 1 && LockCalls == 1 && UnlockCalls == 1);

    Device = NewController();
    Busy = 1;
    HOST_CHECK(!i8042QuiesceMouse(&Device));
    HOST_CHECK(Writes == 0 && LockCalls == 1 && UnlockCalls == 1);

    Device = NewController();
    ActiveController = &Device;
    Device.CurrentIrp = &FirstIrp;
    Device.CurrentIrpDevice = &Device8042;
    FirstIrp.IoStatus.Status = STATUS_UNSUCCESSFUL;
    Completions = Starts = 0;
    ExpectedStatus = STATUS_SUCCESS;
    Device.PacketTimer.Header.Inserted = TRUE;
    i8042FinishPacket(&Device, STATUS_SUCCESS);
    HOST_CHECK(Completions == 1 && Starts == 1);
    HOST_CHECK(Device.CurrentIrp == &NextIrp && Device.CurrentIrpDevice == &Device8042);
    /* A finished packet cancels its own timer */
    HOST_CHECK(CancelCalls == 1 && !Device.PacketTimer.Header.Inserted);

    Device = NewController();
    ActiveController = &Device;
    FirstIrp.IoStatus.Status = STATUS_SUCCESS;
    Completions = Starts = 0;
    ExpectedStatus = STATUS_IO_TIMEOUT;
    i8042FailPacket(&Device8042, &FirstIrp, STATUS_IO_TIMEOUT);
    HOST_CHECK(Completions == 1 && Starts == 1);
    HOST_CHECK(Device.CurrentIrp == &NextIrp && Device.CurrentIrpDevice == &Device8042);

    /* A command the device never acknowledges fails with STATUS_IO_TIMEOUT once its timer expires */
    Device = NewController();
    ActiveController = &Device;
    Device.CurrentIrp = &FirstIrp;
    Device.CurrentIrpDevice = &Device8042;
    Device.Packet.Bytes = Typematic;
    Device.Packet.ByteCount = 2;
    Device.Packet.CurrentByte = 1;
    Device.Packet.State = SendingBytes;
    Device.PacketResends = 2;
    Device.PacketTimer.Header.SignalState = 1;
    FirstIrp.IoStatus.Status = STATUS_SUCCESS;
    ExpectedStatus = STATUS_IO_TIMEOUT;
    RunTimeoutDpc(&Device);
    HOST_CHECK(Device.Packet.State == Idle && Device.PacketResends == 0);
    HOST_CHECK(Completions == 1 && Starts == 1 && CancelCalls == 1);
    HOST_CHECK(TestErrors == 1 && TestErrorValue == 0xf3);
    HOST_CHECK(Device.CurrentIrp == &NextIrp);
    HOST_CHECK(LockCalls == 1 && UnlockCalls == 1 && LockDepth == 0);

    Device = NewController();
    ActiveController = &Device;
    Device.CurrentIrp = &FirstIrp;
    Device.CurrentIrpDevice = &Device8042;
    Device.Packet.Bytes = &InvalidCommand;
    Device.Packet.ByteCount = 0;
    Device.Packet.State = SendingBytes;
    Device.PacketTimer.Header.SignalState = 1;
    ExpectedStatus = STATUS_IO_TIMEOUT;
    RunTimeoutDpc(&Device);
    HOST_CHECK(Device.Packet.State == Idle && Completions == 1 && Starts == 1);
    HOST_CHECK(TestErrors == 1 && TestErrorValue == 0);

    Device = NewController();
    ActiveController = &Device;
    Device.CurrentIrp = &FirstIrp;
    Device.CurrentIrpDevice = &Device8042;
    Device.Packet.Bytes = NULL;
    Device.Packet.ByteCount = 0;
    Device.Packet.State = SendingBytes;
    Device.PacketTimer.Header.SignalState = 1;
    ExpectedStatus = STATUS_IO_TIMEOUT;
    RunTimeoutDpc(&Device);
    HOST_CHECK(Device.Packet.State == Idle && Completions == 1 && Starts == 1);
    HOST_CHECK(TestErrors == 1 && TestErrorValue == 0);

    Device = NewController();
    ActiveController = &Device;
    Device.CurrentIrp = &FirstIrp;
    Device.CurrentIrpDevice = &Device8042;
    Device.Packet.Bytes = Typematic;
    Device.Packet.ByteCount = 2;
    Device.Packet.CurrentByte = 2;
    Device.Packet.State = SendingBytes;
    Device.PacketTimer.Header.SignalState = 1;
    InjectAckDuringTimerRead = 1;
    RunTimeoutDpc(&Device);
    HOST_CHECK(!InjectAckDuringTimerRead && Device.Packet.State == Idle && Device.PacketComplete);
    HOST_CHECK(Completions == 0 && Device.CurrentIrp == &FirstIrp);
    Device.PacketComplete = FALSE;
    ExpectedStatus = STATUS_SUCCESS;
    i8042FinishPacket(&Device, STATUS_SUCCESS);
    HOST_CHECK(Completions == 1 && Starts == 1 && Device.CurrentIrp == &NextIrp);

    /* An expiry of a timer the next packet re-armed leaves that packet alone */
    Device = NewController();
    ActiveController = &Device;
    Device.CurrentIrp = &FirstIrp;
    Device.CurrentIrpDevice = &Device8042;
    Device.Packet.Bytes = Typematic;
    Device.Packet.State = SendingBytes;
    Device.PacketTimer.Header.Inserted = TRUE;
    RunTimeoutDpc(&Device);
    HOST_CHECK(Device.Packet.State == SendingBytes && Device.PacketTimer.Header.Inserted);
    HOST_CHECK(Completions == 0 && CancelCalls == 0 && LockCalls == 1 && UnlockCalls == 1 && TestErrors == 0);

    /* Nor does an expiry after the packet already finished */
    Device = NewController();
    Device.PacketTimer.Header.SignalState = 1;
    RunTimeoutDpc(&Device);
    HOST_CHECK(Device.Packet.State == Idle && Completions == 0 && CancelCalls == 0);

    /* Without a connected interrupt there is nothing to time out */
    Device = NewController();
    Device.HighestDIRQLInterrupt = NULL;
    Device.Packet.State = SendingBytes;
    Device.PacketTimer.Header.SignalState = 1;
    RunTimeoutDpc(&Device);
    HOST_CHECK(Device.Packet.State == SendingBytes && Completions == 0 && LockCalls == 0);

    /* A packet is refused unless its device's interrupt is initialized and a synchronizing interrupt is connected */
    HOST_CHECK(I8042CorePacketStatus(FALSE, FIRST_INTERRUPT) == STATUS_DEVICE_NOT_READY);
    HOST_CHECK(I8042CorePacketStatus(TRUE, NULL) == STATUS_DEVICE_NOT_READY);
    HOST_CHECK(I8042CorePacketStatus(FALSE, NULL) == STATUS_DEVICE_NOT_READY);
    HOST_CHECK(I8042CorePacketStatus(TRUE, FIRST_INTERRUPT) == STATUS_SUCCESS);

    /* The first connected interrupt synchronizes until one at the highest DIRQL connects */
    HOST_CHECK(I8042CoreSyncInterrupt(NULL, FIRST_INTERRUPT, 5, 6) == FIRST_INTERRUPT);
    HOST_CHECK(I8042CoreSyncInterrupt(FIRST_INTERRUPT, SECOND_INTERRUPT, 6, 6) == SECOND_INTERRUPT);
    HOST_CHECK(I8042CoreSyncInterrupt(SECOND_INTERRUPT, FIRST_INTERRUPT, 5, 6) == SECOND_INTERRUPT);

    Device = NewController();
    Device.Settings.PollingIterations = 12000;
    HOST_CHECK(i8042ReadResetReply(&Device, 0, &Value) == STATUS_IO_TIMEOUT);
    HOST_CHECK(Clock == 10000000 && Stalls == 20000);

    Device = NewController();
    Device.Settings.PollingIterations = 12000;
    HOST_CHECK(i8042ReadResetReply(&Device, 1, &Value) == STATUS_IO_TIMEOUT);
    HOST_CHECK(Clock == 40000000 && Stalls == 80000);

    Device = NewController();
    Queue[0].Mouse = 1; Queue[0].Value = 0xaa;
    Count = 1;
    Arrival = 25000000;
    HOST_CHECK(i8042ReadResetReply(&Device, 1, &Value) == STATUS_SUCCESS);
    HOST_CHECK(Value == 0xaa && Clock == 25000000 && Count == 0);

    Device = NewController();
    Queue[0].Mouse = 1; Queue[0].Value = 0xfa;
    Count = 1;
    HOST_CHECK(i8042ReadResetReply(&Device, 0, &Value) == STATUS_SUCCESS);
    HOST_CHECK(Value == 0xfa && Stalls == 0 && Count == 0);
    return HOST_CHECK_DONE();
}
