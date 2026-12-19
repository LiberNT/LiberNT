/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A keyboard DPC that runs while another delivers hands its key over and each key is delivered once
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/input/i8042prt/keyboard.c"
#include <hostrt.h>
#include <pthread.h>
#include <stdio.h>

static volatile LONG Lock, Entered, Gate, Active, Overlap, DeliveredCount;
static ULONG Delivered[8];
static PORT_DEVICE_EXTENSION Port;
static KEYBOARD_INPUT_DATA Data[4];
static I8042_KEYBOARD_EXTENSION Device;

/* A real spin lock: the two DPCs run on two threads */
KIRQL KeAcquireInterruptSpinLock(PKINTERRUPT Interrupt)
{
    HOST_CHECK(Interrupt);
    while (__atomic_exchange_n(&Lock, 1, __ATOMIC_ACQUIRE))
        ;
    return DISPATCH_LEVEL;
}

VOID KeReleaseInterruptSpinLock(PKINTERRUPT Interrupt, KIRQL OldIrql)
{
    HOST_CHECK(Interrupt && OldIrql == DISPATCH_LEVEL);
    __atomic_store_n(&Lock, 0, __ATOMIC_RELEASE);
}

BOOLEAN i8042AcquireInterrupt(PPORT_DEVICE_EXTENSION DeviceExtension, PI8042_INTERRUPT_LOCK InterruptLock)
{
    InterruptLock->Interrupt = DeviceExtension->HighestDIRQLInterrupt;
    if (!InterruptLock->Interrupt)
        return FALSE;
    InterruptLock->TableIrql = DISPATCH_LEVEL;
    InterruptLock->InterruptIrql = KeAcquireInterruptSpinLock(InterruptLock->Interrupt);
    return TRUE;
}

VOID i8042ReleaseInterrupt(PPORT_DEVICE_EXTENSION DeviceExtension, PI8042_INTERRUPT_LOCK InterruptLock)
{
    (void)DeviceExtension;
    KeReleaseInterruptSpinLock(InterruptLock->Interrupt, InterruptLock->InterruptIrql);
}

/* The first delivery waits at the gate until the second DPC has run */
static VOID NTAPI Callback(PDEVICE_OBJECT Object, PKEYBOARD_INPUT_DATA Start, PKEYBOARD_INPUT_DATA End, PULONG Count)
{
    LONG WasActive = __atomic_fetch_add(&Active, 1, __ATOMIC_SEQ_CST);
    LONG First = __atomic_exchange_n(&Entered, 1, __ATOMIC_SEQ_CST) == 0;
    (void)Object;
    if (WasActive)
        __atomic_fetch_add(&Overlap, 1, __ATOMIC_SEQ_CST);
    for (; Start != End; Start++)
    {
        LONG Slot = __atomic_fetch_add(&DeliveredCount, 1, __ATOMIC_SEQ_CST);
        if (Slot >= 8)
            HostFail("too many keys delivered");
        Delivered[Slot] = Start->MakeCode;
    }
    if (First)
        while (!__atomic_load_n(&Gate, __ATOMIC_SEQ_CST))
            ;
    *Count = (ULONG)(End - Device.KeyboardBuffer);
    __atomic_fetch_sub(&Active, 1, __ATOMIC_SEQ_CST);
}

static void *RunDpc(void *Argument)
{
    (void)Argument;
    HostIrql = DISPATCH_LEVEL;
    i8042KbdDpcRoutine(NULL, &Device, NULL, NULL);
    return NULL;
}

int main(void)
{
    pthread_t Worker;
    KIRQL Irql;

    Port.HighestDIRQLInterrupt = (PKINTERRUPT)1;
    Device.Common.PortDeviceExtension = &Port;
    Device.KeyboardBuffer = Data;
    Device.KeyboardData.ClassService = (PVOID)Callback;
    Device.KeyboardData.ClassDeviceObject = (PDEVICE_OBJECT)&Device;
    Device.KeyComplete = TRUE;
    Device.KeysInBuffer = 1;
    Data[0].MakeCode = 1;

    if (pthread_create(&Worker, NULL, RunDpc, NULL))
        HostFail("no thread");
    while (!__atomic_load_n(&Entered, __ATOMIC_SEQ_CST))
        ;

    /* A key arrives and its DPC runs while the first one is still in the class driver */
    Irql = KeAcquireInterruptSpinLock(Port.HighestDIRQLInterrupt);
    Data[Device.KeysInBuffer++].MakeCode = 2;
    Device.KeyComplete = TRUE;
    KeReleaseInterruptSpinLock(Port.HighestDIRQLInterrupt, Irql);
    RunDpc(NULL);

    __atomic_store_n(&Gate, 1, __ATOMIC_SEQ_CST);
    pthread_join(Worker, NULL);

    HOST_CHECK_MSG(!Overlap && DeliveredCount == 2 && Delivered[0] == 1 && Delivered[1] == 2 && !Device.KeysInBuffer && !Device.KeyboardDpcState,
                   "overlap=%d delivered=%d [%u %u] remaining=%u state=%d", Overlap, DeliveredCount, Delivered[0], Delivered[1],
                   Device.KeysInBuffer, Device.KeyboardDpcState);
    return HOST_CHECK_DONE();
}
