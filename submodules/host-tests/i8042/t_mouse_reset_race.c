/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The mouse reset timer is rearmed, cancelled and stopped without losing packets or marking the mouse absent
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/input/i8042prt/mouse.c"
#include <hostrt.h>

static int LockHeld, TimerHeld, InjectCancel, CancelCalls, Delivered;
static PI8042_MOUSE_EXTENSION InjectedDevice;

KIRQL KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK SpinLock)
{
    (void)SpinLock;
    HOST_CHECK(!TimerHeld);
    TimerHeld = 1;
    return DISPATCH_LEVEL;
}

VOID KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql)
{
    (void)SpinLock;
    HOST_CHECK(TimerHeld && NewIrql == DISPATCH_LEVEL);
    TimerHeld = 0;
}

KIRQL KeAcquireInterruptSpinLock(PKINTERRUPT Interrupt)
{
    HOST_CHECK(Interrupt && !LockHeld);
    LockHeld = 1;
    return DISPATCH_LEVEL;
}

VOID KeReleaseInterruptSpinLock(PKINTERRUPT Interrupt, KIRQL OldIrql)
{
    HOST_CHECK(Interrupt && OldIrql == DISPATCH_LEVEL && LockHeld);
    LockHeld = 0;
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

/* The timer is queued (Reserved1) and signalled (SignalState); arming it can race with a reset that ends */
BOOLEAN KeCancelTimer(PKTIMER Timer)
{
    BOOLEAN Was = Timer->Header.Reserved1 != 0;
    HOST_CHECK(TimerHeld && !LockHeld);
    CancelCalls++;
    Timer->Header.Reserved1 = 0;
    return Was;
}

BOOLEAN KeSetTimer(PKTIMER Timer, LARGE_INTEGER DueTime, PKDPC Dpc)
{
    (void)DueTime;
    (void)Dpc;
    Timer->Header.Reserved1 = 1;
    Timer->Header.SignalState = 0;
    if (InjectCancel)
    {
        KIRQL Old;
        InjectCancel = 0;
        Old = KeAcquireInterruptSpinLock(InjectedDevice->Common.PortDeviceExtension->HighestDIRQLInterrupt);
        InjectedDevice->MouseState = MouseIdle;
        InjectedDevice->MouseTimeoutState = TimeoutCancel;
        KeReleaseInterruptSpinLock(InjectedDevice->Common.PortDeviceExtension->HighestDIRQLInterrupt, Old);
    }
    return FALSE;
}

BOOLEAN KeReadStateTimer(PKTIMER Timer)
{
    HOST_CHECK(TimerHeld && !LockHeld);
    return Timer->Header.SignalState != 0;
}

static VOID NTAPI Callback(PDEVICE_OBJECT Object, PMOUSE_INPUT_DATA Start, PMOUSE_INPUT_DATA End, PULONG Count)
{
    (void)Object;
    HOST_CHECK(!LockHeld && End - Start == 1);
    Delivered++;
    *Count = 1;
}

int main(void)
{
    static PORT_DEVICE_EXTENSION Port;
    static I8042_MOUSE_EXTENSION Device;
    static MOUSE_INPUT_DATA Data[3];
    PKTIMER Timer = &Device.TimerMouseTimeout;
    int Calls;

    HostIrql = DISPATCH_LEVEL;
    Port.Settings.MouseDataQueueSize = 3;
    Port.HighestDIRQLInterrupt = (PKINTERRUPT)1;
    Port.Flags = MOUSE_PRESENT;
    Device.Common.PortDeviceExtension = &Port;
    Device.MouseBuffer = Data;
    Device.MouseState = MouseResetting;
    Device.MouseTimeoutState = TimeoutStart;
    KeInitializeTimer(Timer);
    Timer->Header.SignalState = 1;

    /* An expiry seen before the DPC that arms the reset timer does not count */
    i8042DpcRoutineMouseTimeout(NULL, &Device, NULL, NULL);
    HOST_CHECK(Port.Flags & MOUSE_PRESENT);
    i8042MouDpcRoutine(NULL, &Device, NULL, NULL);
    HOST_CHECK_MSG(Timer->Header.Reserved1 && !Timer->Header.SignalState, "expired timer was not rearmed for the new reset");
    i8042DpcRoutineMouseTimeout(NULL, &Device, NULL, NULL);
    HOST_CHECK(Port.Flags & MOUSE_PRESENT);
    Timer->Header.Reserved1 = 0;
    Timer->Header.SignalState = 1;
    i8042DpcRoutineMouseTimeout(NULL, &Device, NULL, NULL);
    HOST_CHECK(!(Port.Flags & MOUSE_PRESENT));

    /* Arming the reset timer still delivers a packet that is already complete */
    Port.Flags = MOUSE_PRESENT;
    Device.MouseState = MouseResetting;
    Device.MouseTimeoutState = TimeoutStart;
    Device.MouseInBuffer = 1;
    Device.MouseComplete = TRUE;
    Device.MouseData.ClassService = (PVOID)Callback;
    i8042MouDpcRoutine(NULL, &Device, NULL, NULL);
    HOST_CHECK_MSG(Delivered == 1 && Device.MouseInBuffer == 0, "starting reset timer stranded an already complete mouse packet");

    /* The reset ends while its timer is being armed */
    Delivered = 0;
    Device.MouseState = MouseResetting;
    Device.MouseTimeoutState = TimeoutStart;
    Timer->Header.SignalState = 1;
    Device.MouseInBuffer = 1;
    Device.MouseComplete = TRUE;
    InjectedDevice = &Device;
    InjectCancel = 1;
    i8042MouDpcRoutine(NULL, &Device, NULL, NULL);
    HOST_CHECK(Device.MouseTimeoutState == TimeoutCancel);
    i8042DpcRoutineMouseTimeout(NULL, &Device, NULL, NULL);
    HOST_CHECK(Port.Flags & MOUSE_PRESENT);
    i8042MouDpcRoutine(NULL, &Device, NULL, NULL);
    HOST_CHECK(Device.MouseTimeoutState == NoChange && !Timer->Header.Reserved1);
    HOST_CHECK(Delivered == 1 && Device.MouseInBuffer == 0);

    /* A stopped timer stays stopped */
    Timer->Header.Reserved1 = 1;
    i8042StopMouseTimer(&Device, TRUE);
    HOST_CHECK(Device.Common.MouseTimerStopping && !Timer->Header.Reserved1);
    Timer->Header.SignalState = 1;
    i8042DpcRoutineMouseTimeout(NULL, &Device, NULL, NULL);
    HOST_CHECK(Port.Flags & MOUSE_PRESENT);
    Device.MouseState = MouseResetting;
    Device.MouseTimeoutState = TimeoutStart;
    i8042MouDpcRoutine(NULL, &Device, NULL, NULL);
    HOST_CHECK(!Timer->Header.Reserved1);
    Calls = CancelCalls;
    i8042StopMouseTimer(&Device, FALSE);
    HOST_CHECK(CancelCalls == Calls);
    return HOST_CHECK_DONE();
}
