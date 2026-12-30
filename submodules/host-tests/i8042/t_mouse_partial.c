/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Partial mouse packets and partial transfers to the class driver keep the queue in bounds and in order
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/input/i8042prt/mouse.c"
#include <hostrt.h>

static int LockHeld;
static void (*BeforeReleaseHook)(void), (*AfterReleaseHook)(void);

/* The DPC state is released by the exchange of 1 for 0; a hook runs another DPC just before or just after it */
LONG InterlockedCompareExchange(LONG volatile *Destination, LONG Exchange, LONG Comperand)
{
    LONG Old;
    if (Exchange == 0 && Comperand == 1 && BeforeReleaseHook)
    {
        void (*Hook)(void) = BeforeReleaseHook;
        BeforeReleaseHook = NULL;
        Hook();
    }
    Old = *Destination;
    if (Old == Comperand)
        *Destination = Exchange;
    if (Old == Comperand && Exchange == 0 && Comperand == 1 && AfterReleaseHook)
    {
        void (*Hook)(void) = AfterReleaseHook;
        AfterReleaseHook = NULL;
        Hook();
    }
    return Old;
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

static void Setup(PPORT_DEVICE_EXTENSION Port, ULONG Queue, PI8042_MOUSE_EXTENSION Device, PMOUSE_INPUT_DATA Data, ULONG InBuffer, PVOID Service)
{
    memset(Port, 0, sizeof(*Port));
    memset(Device, 0, sizeof(*Device));
    Port->Settings.MouseDataQueueSize = Queue;
    Port->Settings.MouseSynchIn100ns = 10;
    Port->HighestDIRQLInterrupt = (PKINTERRUPT)1;
    Device->Common.PortDeviceExtension = Port;
    Device->MouseBuffer = Data;
    Device->MouseInBuffer = InBuffer;
    Device->MouseComplete = TRUE;
    Device->MouseState = MouseIdle;
    Device->MouseType = GenericPS2;
    Device->MouseHook.QueueMousePacket = i8042MouQueuePacket;
    Device->MouseHook.CallContext = Device;
    Device->MouseData.ClassService = Service;
    Device->MouseData.ClassDeviceObject = (PDEVICE_OBJECT)Device;
    KeInitializeTimer(&Device->TimerMouseTimeout);
}

static int AppendComplete, ChangeCount;
static ULONG TransferCount, InitialCount;

static VOID NTAPI Callback(PDEVICE_OBJECT Object, PMOUSE_INPUT_DATA Start, PMOUSE_INPUT_DATA End, PULONG Count)
{
    PI8042_MOUSE_EXTENSION Device = (PI8042_MOUSE_EXTENSION)Object;
    HOST_CHECK(!LockHeld && (ULONG)(End - Start) == InitialCount);
    if (AppendComplete)
    {
        i8042MouHandle(Device, 0x08);
        i8042MouHandle(Device, 0x03);
        i8042MouHandle(Device, 0x04);
    }
    i8042MouHandle(Device, 0x19);
    Device->MouseBuffer[Device->MouseInBuffer].ExtraInformation = 0x1234;
    if (ChangeCount)
        Device->MouseInBuffer = 0;
    *Count = TransferCount;
}

static void Run(int Append, ULONG Initial, ULONG Transfer)
{
    static PORT_DEVICE_EXTENSION Port;
    static I8042_MOUSE_EXTENSION Device;
    MOUSE_INPUT_DATA Data[7] = { { 0 } };
    ULONG Index = Initial - Transfer + (Append ? 1 : 0);
    Data[0].LastX = 10;
    Data[6].ExtraInformation = 0xcafebabe;
    if (Initial == 2)
        Data[1].LastX = 20;
    Setup(&Port, 6, &Device, Data, Initial, (PVOID)Callback);
    AppendComplete = Append;
    InitialCount = Initial;
    TransferCount = Transfer;
    ChangeCount = 0;
    i8042MouDpcRoutine(NULL, &Device, NULL, NULL);
    HOST_CHECK(Device.MouseInBuffer == Index && Device.MouseState == XMovement);
    if (Initial == 2 && Transfer == 1)
        HOST_CHECK(Data[0].LastX == 20);
    if (Initial == 2 && Transfer == 0)
        HOST_CHECK(Data[0].LastX == 10 && Data[1].LastX == 20);
    if (Append)
        HOST_CHECK(Data[Index - 1].LastX == 3 && Data[Index - 1].LastY == -4);
    i8042MouHandle(&Device, 0xfe);
    i8042MouHandle(&Device, 0x02);
    HOST_CHECK_MSG(Device.MouseInBuffer == Index + 1 && Data[Index].LastX == -2 && Data[Index].LastY == -2 &&
                   (Data[Index].ButtonFlags & MOUSE_LEFT_BUTTON_DOWN) && Data[Index].ExtraInformation == 0x1234,
                   "append=%d initial=%u transferred=%u count=%u x=%d y=%d buttons=%x", Append, Initial, Transfer,
                   Device.MouseInBuffer, Data[Index].LastX, Data[Index].LastY, Data[Index].ButtonFlags);
    i8042MouHandle(&Device, 0x08);
    i8042MouHandle(&Device, 0x00);
    i8042MouHandle(&Device, 0x00);
    HOST_CHECK(Device.MouseInBuffer == Index + 2 && (Data[Index + 1].ButtonFlags & MOUSE_LEFT_BUTTON_UP));
    HOST_CHECK(Data[6].ExtraInformation == 0xcafebabe);
}

static void InvalidCount(void)
{
    static PORT_DEVICE_EXTENSION Port;
    static I8042_MOUSE_EXTENSION Device;
    MOUSE_INPUT_DATA Data[2] = { { 0 } };
    Setup(&Port, 2, &Device, Data, 1, (PVOID)Callback);
    AppendComplete = 0;
    InitialCount = 1;
    TransferCount = 1;
    ChangeCount = 1;
    i8042MouDpcRoutine(NULL, &Device, NULL, NULL);
    HOST_CHECK(Device.MouseInBuffer == 0);
}

static void OverreportedCount(void)
{
    static PORT_DEVICE_EXTENSION Port;
    static I8042_MOUSE_EXTENSION Device;
    MOUSE_INPUT_DATA Data[5] = { { 0 } };
    Data[0].LastX = 10;
    Data[4].ExtraInformation = 0xcafebabe;
    Setup(&Port, 4, &Device, Data, 1, (PVOID)Callback);
    AppendComplete = 1;
    InitialCount = 1;
    TransferCount = 2;
    ChangeCount = 0;
    i8042MouDpcRoutine(NULL, &Device, NULL, NULL);
    HOST_CHECK(Device.MouseInBuffer == 2 && Data[0].LastX == 10 && Data[1].LastX == 3);
    HOST_CHECK(Data[2].ExtraInformation == 0x1234 && Data[4].ExtraInformation == 0xcafebabe);
}

static int CallbackDepth, CallbackCalls;

static VOID NTAPI OverlapCallback(PDEVICE_OBJECT Object, PMOUSE_INPUT_DATA Start, PMOUSE_INPUT_DATA End, PULONG Count)
{
    PI8042_MOUSE_EXTENSION Device = (PI8042_MOUSE_EXTENSION)Object;
    if (CallbackDepth)
        HostFail("mouse callbacks overlap and can deliver the same prefix twice");
    HOST_CHECK(!LockHeld && End - Start == 1);
    ++CallbackCalls;
    if (CallbackCalls == 1)
    {
        HOST_CHECK(Start[0].LastX == 10);
        Device->MouseBuffer[Device->MouseInBuffer].LastX = 20;
        i8042MouQueuePacket(Device);
        CallbackDepth = 1;
        i8042MouDpcRoutine(NULL, Device, NULL, NULL);
        CallbackDepth = 0;
    }
    else
    {
        HOST_CHECK(CallbackCalls == 2 && Start[0].LastX == 20);
    }
    *Count = 1;
}

static void OverlapDelivery(void)
{
    static PORT_DEVICE_EXTENSION Port;
    static I8042_MOUSE_EXTENSION Device;
    MOUSE_INPUT_DATA Data[5] = { { 0 } };
    Data[0].LastX = 10;
    Setup(&Port, 4, &Device, Data, 1, (PVOID)OverlapCallback);
    i8042MouDpcRoutine(NULL, &Device, NULL, NULL);
    HOST_CHECK(CallbackCalls == 2 && Device.MouseInBuffer == 0);
}

static PI8042_MOUSE_EXTENSION HandoffDevice;
static int HandoffCalls;

static VOID NTAPI HandoffCallback(PDEVICE_OBJECT Object, PMOUSE_INPUT_DATA Start, PMOUSE_INPUT_DATA End, PULONG Transferred)
{
    (void)Object;
    ++HandoffCalls;
    HOST_CHECK(End - Start == 1 && Start[0].LastX == (LONG)HandoffCalls);
    *Transferred = 1;
}

static void InjectHandoff(void)
{
    HandoffDevice->MouseBuffer[HandoffDevice->MouseInBuffer++].LastX = 2;
    HandoffDevice->MouseComplete = TRUE;
    i8042MouDpcRoutine(NULL, HandoffDevice, NULL, NULL);
}

static void Handoff(int Before)
{
    static PORT_DEVICE_EXTENSION Port;
    static I8042_MOUSE_EXTENSION Device;
    MOUSE_INPUT_DATA Data[5] = { { 0 } };
    Data[0].LastX = 1;
    Data[4].ExtraInformation = 0xabcdef;
    Setup(&Port, 4, &Device, Data, 1, (PVOID)HandoffCallback);
    HandoffDevice = &Device;
    HandoffCalls = 0;
    if (Before)
        BeforeReleaseHook = InjectHandoff;
    else
        AfterReleaseHook = InjectHandoff;
    i8042MouDpcRoutine(NULL, &Device, NULL, NULL);
    HOST_CHECK(HandoffCalls == 2 && Device.MouseInBuffer == 0 && Device.MouseDpcState == 0);
    HOST_CHECK(!BeforeReleaseHook && !AfterReleaseHook);
    HOST_CHECK(Data[4].ExtraInformation == 0xabcdef);
}

int main(void)
{
    HostIrql = DISPATCH_LEVEL;
    Handoff(1);
    Handoff(0);
    OverlapDelivery();
    Run(0, 1, 1);
    Run(1, 1, 1);
    Run(1, 2, 2);
    Run(0, 2, 1);
    Run(1, 2, 1);
    Run(0, 2, 0);
    InvalidCount();
    OverreportedCount();
    return HOST_CHECK_DONE();
}
