/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A USB host controller that stops while its idle work item runs keeps no flag for its next start
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include "drivers/usb/usbport/async.c"
#include "drivers/usb/usbport/miniport.c"
#include "drivers/usb/usbport/services.c"
#include "drivers/usb/usbport/buffer.c"
#include "drivers/usb/usbport/bounce.c"
#include "drivers/usb/usbport/transfer.c"
#include "drivers/usb/usbport/map.c"
#include "drivers/usb/usbport/timer.c"
#include "drivers/usb/usbport/ttclear.c"
#include "drivers/usb/usbport/idle.c"
#include "drivers/usb/usbport/companion.c"
#include "drivers/usb/usbport/interrupt.c"
#include "drivers/usb/usbport/worker.c"
#include "usbport_endpoint.h"
#include "drivers/usb/usbport/pnp.c"
#include <hostrt.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>

#define STALE (USBPORT_TMFLAG_HC_SUSPENDED | USBPORT_TMFLAG_RH_SUSPENDED | USBPORT_TMFLAG_WAKE | USBPORT_TMFLAG_IDLE_QUEUEITEM_ON)

static struct
{
    USBPORT_DEVICE_EXTENSION Extension;
    UCHAR MiniPort[64];
} Controller;
static USBPORT_MINIPORT_INTERFACE Interface;
static DEVICE_OBJECT Fdo;
static ULONG Steps, StopStep;
static BOOLEAN Go, HasStopped, IsWaiting, IsTimerStopped;
static __thread BOOLEAN IsStopThread;

/* The idle work item runs one instruction after the other while it holds the lock of the flags */
static VOID SetTrap(BOOLEAN IsOn)
{
    if (IsOn)
        __asm__ volatile("pushfq; orq $0x100, (%%rsp); popfq" ::: "cc", "memory");
    else
        __asm__ volatile("pushfq; andq $~0x100, (%%rsp); popfq" ::: "cc", "memory");
}

VOID FASTCALL KefAcquireSpinLockAtDpcLevel(PKSPIN_LOCK Lock)
{
    while (__atomic_exchange_n(Lock, 1, __ATOMIC_SEQ_CST))
    {
        if (IsStopThread)
            __atomic_store_n(&IsWaiting, TRUE, __ATOMIC_SEQ_CST);
        sched_yield();
    }
    if (!IsStopThread && Lock == &Controller.Extension.TimerFlagsSpinLock)
        SetTrap(TRUE);
}

/* The stop has the timer behind it and goes on when the work item has come to its place */
static VOID AwaitStep(VOID)
{
    __atomic_store_n(&IsTimerStopped, TRUE, __ATOMIC_SEQ_CST);
    while (!__atomic_load_n(&Go, __ATOMIC_SEQ_CST))
        sched_yield();
}

VOID FASTCALL KefReleaseSpinLockFromDpcLevel(PKSPIN_LOCK Lock)
{
    if (!IsStopThread)
        SetTrap(FALSE);
    __atomic_store_n(Lock, 0, __ATOMIC_SEQ_CST);
    if (IsStopThread && Lock == &Controller.Extension.TimerFlagsSpinLock && !IsTimerStopped)
        AwaitStep();
}

/* At one of the instructions the other processor stops the controller, until it is through or has to wait for the lock */
static VOID Step(int Signal, siginfo_t *Information, void *Context)
{
    if (Steps++ != StopStep)
        return;
    __atomic_store_n(&Go, TRUE, __ATOMIC_SEQ_CST);
    while (!__atomic_load_n(&HasStopped, __ATOMIC_SEQ_CST) && !__atomic_load_n(&IsWaiting, __ATOMIC_SEQ_CST))
        sched_yield();
}

static void *Stop(void *Argument)
{
    IsStopThread = TRUE;
    HOST_CHECK(USBPORT_StopDevice(&Fdo) == STATUS_SUCCESS);
    __atomic_store_n(&HasStopped, TRUE, __ATOMIC_SEQ_CST);
    return NULL;
}

PIRP NTAPI IoCsqRemoveNextIrp(PIO_CSQ Csq, PVOID PeekContext)
{
    return NULL;
}

VOID NTAPI IoFreeWorkItem(PIO_WORKITEM WorkItem) { }

int main(void)
{
    struct sigaction Action = { .sa_sigaction = Step, .sa_flags = SA_SIGINFO };
    PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
    pthread_t Thread;

    sigaction(SIGTRAP, &Action, NULL);
    for (StopStep = 0, Steps = 1; StopStep < Steps; StopStep++)
    {
        memset(&Controller, 0, sizeof(Controller));
        Fdo.DeviceExtension = Extension;
        Extension->CommonExtension.SelfDevice = &Fdo;
        Extension->MiniPortExt = Controller.MiniPort;
        Extension->MiniPortInterface = &Interface;
        USBPORT_InitializeAsyncCallbacks(Extension);
        InitializeListHead(&Extension->Aux.TransportRegistrationList);
        InitializeListHead(&Extension->Aux.TimeSyncTrackingList);
        Extension->TimerFlags = STALE;
        Go = HasStopped = IsWaiting = IsTimerStopped = FALSE;
        if (pthread_create(&Thread, NULL, Stop, NULL))
            HostFail("no thread");
        while (!__atomic_load_n(&IsTimerStopped, __ATOMIC_SEQ_CST))
            sched_yield();

        Steps = 0;
        USBPORT_IdleWorker(&Fdo, NULL, NULL);
        __atomic_store_n(&Go, TRUE, __ATOMIC_SEQ_CST);
        pthread_join(Thread, NULL);
        HOST_CHECK_MSG(!Extension->TimerFlags, "stopped at instruction %u of the work item: flags 0x%x are left", (unsigned)StopStep,
                       (unsigned)Extension->TimerFlags);
    }
    HOST_CHECK_MSG(StopStep > 5, "only %u instructions", (unsigned)StopStep);
    return HOST_CHECK_DONE();
}
