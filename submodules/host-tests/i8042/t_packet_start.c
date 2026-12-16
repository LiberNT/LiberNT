/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A PS/2 command is admitted only when the controller is free, and owns the packet timer only once it is sent
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/input/i8042prt/i8042prt.c"
#include <hostrt.h>
#include <stdio.h>

static int TimerHeld, IrqHeld, SetCalls, WriteCalls, FailCalls, SetWithoutTimerLock, WriteOk = 1;
static NTSTATUS FailedStatus;

NTSTATUS I8042CorePacketStatus(BOOLEAN Initialized, PKINTERRUPT SyncInterrupt)
{
    return Initialized && SyncInterrupt ? STATUS_SUCCESS : STATUS_DEVICE_NOT_READY;
}

KIRQL KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK SpinLock)
{
    (void)SpinLock;
    HOST_CHECK(!TimerHeld && !IrqHeld);
    TimerHeld = 1;
    return DISPATCH_LEVEL;
}

VOID KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql)
{
    (void)SpinLock;
    HOST_CHECK(TimerHeld && !IrqHeld && NewIrql == DISPATCH_LEVEL);
    TimerHeld = 0;
}

KIRQL KeAcquireInterruptSpinLock(PKINTERRUPT Interrupt)
{
    HOST_CHECK(Interrupt && !IrqHeld);
    IrqHeld = 1;
    return DISPATCH_LEVEL;
}

VOID KeReleaseInterruptSpinLock(PKINTERRUPT Interrupt, KIRQL OldIrql)
{
    HOST_CHECK(Interrupt && IrqHeld && OldIrql == DISPATCH_LEVEL);
    IrqHeld = 0;
}

BOOLEAN i8042AcquireInterrupt(PPORT_DEVICE_EXTENSION DeviceExtension, PI8042_INTERRUPT_LOCK Lock)
{
    Lock->Interrupt = DeviceExtension->HighestDIRQLInterrupt;
    if (!Lock->Interrupt)
        return FALSE;
    Lock->TableIrql = DISPATCH_LEVEL;
    Lock->InterruptIrql = KeAcquireInterruptSpinLock(Lock->Interrupt);
    return TRUE;
}

VOID i8042ReleaseInterrupt(PPORT_DEVICE_EXTENSION DeviceExtension, PI8042_INTERRUPT_LOCK Lock)
{
    (void)DeviceExtension;
    KeReleaseInterruptSpinLock(Lock->Interrupt, Lock->InterruptIrql);
}

BOOLEAN KeSetTimer(PKTIMER Timer, LARGE_INTEGER DueTime, PKDPC Dpc)
{
    (void)Dpc;
    HOST_CHECK(!IrqHeld && DueTime.QuadPart < 0);
    SetCalls++;
    if (!TimerHeld)
        SetWithoutTimerLock++;
    Timer->Header.Reserved1 = 1;
    Timer->Period++;
    return FALSE;
}

BOOLEAN i8042Write(PPORT_DEVICE_EXTENSION DeviceExtension, PUCHAR Port, UCHAR Value)
{
    (void)DeviceExtension;
    (void)Port;
    (void)Value;
    HOST_CHECK(IrqHeld);
    WriteCalls++;
    return (BOOLEAN)WriteOk;
}

VOID i8042FailPacket(PDEVICE_OBJECT DeviceObject, PIRP Irp, NTSTATUS Result)
{
    (void)DeviceObject;
    (void)Irp;
    HOST_CHECK(!TimerHeld && !IrqHeld);
    FailCalls++;
    FailedStatus = Result;
}

static void Reset(void)
{
    TimerHeld = IrqHeld = SetCalls = WriteCalls = FailCalls = SetWithoutTimerLock = 0;
    WriteOk = 1;
}

int main(void)
{
    static PORT_DEVICE_EXTENSION Port;
    FDO_DEVICE_EXTENSION Fdo = { .Type = Keyboard, .Fdo = (PDEVICE_OBJECT)2 };
    static IRP First, Second;
    UCHAR Bytes[2] = { 0xed, 7 };
    NTSTATUS Status;

    /* A command while another is sent leaves the active one and its timer alone */
    Port.Flags = KEYBOARD_INITIALIZED;
    Port.HighestDIRQLInterrupt = (PKINTERRUPT)1;
    Port.Packet.State = SendingBytes;
    Port.CurrentIrp = &First;
    Port.PacketTimer.Header.Reserved1 = 1;
    Port.PacketTimer.Period = 42;
    Reset();
    Status = i8042StartPacket(&Port, &Fdo, Bytes, 2, &Second);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_BUSY && !SetCalls && Port.PacketTimer.Period == 42 && Port.CurrentIrp == &First,
                   "busy packet changed the active command timer");
    HOST_CHECK(FailCalls == 1 && FailedStatus == STATUS_DEVICE_BUSY && !TimerHeld && !IrqHeld);

    /* A request that still owns the controller makes it busy too */
    Port.Packet.State = Idle;
    Port.CurrentIrp = &First;
    Reset();
    Status = i8042StartPacket(&Port, &Fdo, Bytes, 2, &Second);
    HOST_CHECK(Status == STATUS_DEVICE_BUSY && !SetCalls && Port.CurrentIrp == &First);

    /* An empty command is refused before anything is touched */
    Port.CurrentIrp = NULL;
    Reset();
    Status = i8042StartPacket(&Port, &Fdo, NULL, 0, &Second);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER && !SetCalls && !WriteCalls && FailCalls == 1);

    /* An admitted command arms the timer under its lock once the first byte is out */
    Reset();
    Status = i8042StartPacket(&Port, &Fdo, Bytes, 2, &Second);
    HOST_CHECK(Status == STATUS_PENDING && SetCalls == 1 && !SetWithoutTimerLock && WriteCalls == 1);
    HOST_CHECK(Port.CurrentIrp == &Second && Port.Packet.State == SendingBytes && Port.Packet.CurrentByte == 1 && Port.PacketTimer.Header.Reserved1);

    /* A first byte the controller does not take ends the command without a timer */
    Port.Packet.State = Idle;
    Port.CurrentIrp = NULL;
    Port.PacketTimer.Header.Reserved1 = 0;
    Reset();
    WriteOk = 0;
    Status = i8042StartPacket(&Port, &Fdo, Bytes, 2, &Second);
    HOST_CHECK(Status == STATUS_IO_TIMEOUT && SetCalls == 0 && FailCalls == 1);
    HOST_CHECK(!Port.CurrentIrp && !Port.PacketTimer.Header.Reserved1 && !TimerHeld && !IrqHeld);
    return HOST_CHECK_DONE();
}
