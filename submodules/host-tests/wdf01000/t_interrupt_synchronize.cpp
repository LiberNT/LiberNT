/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WdfInterruptSynchronize runs its callback at DIRQL under the interrupt lock, also before the connect
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define private public
#define protected public
#include "sdk/lib/drivers/wdf/shared/irphandlers/pnp/interruptobject.cpp"
#undef private
#undef protected
#include <hostrt.h>

#define TEST_DIRQL 9
#define CONNECTED ((PKINTERRUPT)&ConnectedObject)

static FX_DRIVER_GLOBALS Globals;
static union { UCHAR Bytes[sizeof(FxInterrupt)]; ULONGLONG Alignment; } Storage;
static FxInterrupt *Interrupt = (FxInterrupt *)&Storage;
static UCHAR ConnectedObject;
static KSPIN_LOCK DriverLock;
static ULONG Callbacks, KernelCalls;
static KIRQL CallbackIrql;
static BOOLEAN LockHeld, CallbackResult;

VOID __cdecl DoTraceLevelMessage(PVOID DriverGlobals, ULONG Level, ULONG Flag, PCSTR Message, ...) { }

extern "C" BOOLEAN NTAPI KeSynchronizeExecution(PKINTERRUPT Object, PKSYNCHRONIZE_ROUTINE Routine, PVOID Context)
{
    KIRQL OldIrql;
    BOOLEAN Result;

    KernelCalls++;
    HOST_CHECK_MSG(Object == CONNECTED, "the kernel was given the interrupt %p", Object);
    if (!Object)
        return FALSE;
    KeRaiseIrql(TEST_DIRQL, &OldIrql);
    KeAcquireSpinLockAtDpcLevel(Interrupt->m_SpinLock);
    Result = Routine(Context);
    KeReleaseSpinLockFromDpcLevel(Interrupt->m_SpinLock);
    KeLowerIrql(OldIrql);
    return Result;
}

static BOOLEAN NTAPI PassiveCallback(WDFINTERRUPT Handle, WDFCONTEXT Context)
{
    FxWaitLock *WaitLock = (FxWaitLock *)Context;

    Callbacks++;
    CallbackIrql = KeGetCurrentIrql();
    LockHeld = WaitLock->m_OwningThread == KeGetCurrentThread();
    return CallbackResult;
}

static VOID TestPassive(VOID)
{
    static union { UCHAR Bytes[sizeof(FxWaitLock)]; ULONGLONG Alignment; } WaitLockStorage;
    FxWaitLock *WaitLock = (FxWaitLock *)&WaitLockStorage;

    memset(&Storage, 0, sizeof(Storage));
    HOST_CHECK(WaitLock->FxWaitLockInternal::Initialize() == STATUS_SUCCESS);
    Interrupt->m_Refcnt = 1;
    Interrupt->m_Globals = &Globals;
    Interrupt->m_PassiveHandling = TRUE;
    Interrupt->m_WaitLock = WaitLock;
    Callbacks = KernelCalls = 0;
    CallbackResult = TRUE;
    HOST_CHECK(Interrupt->Synchronize(PassiveCallback, WaitLock));
    HOST_CHECK_MSG(Callbacks == 1 && !KernelCalls, "passive: %u callbacks, %u kernel calls", (unsigned)Callbacks, (unsigned)KernelCalls);
    HOST_CHECK_MSG(LockHeld && CallbackIrql == PASSIVE_LEVEL, "passive: lock held %d, IRQL %d", LockHeld, CallbackIrql);
    HOST_CHECK(!WaitLock->m_OwningThread);
}

static BOOLEAN NTAPI Callback(WDFINTERRUPT Handle, WDFCONTEXT Context)
{
    HOST_CHECK(Context == &Callbacks);
    Callbacks++;
    CallbackIrql = KeGetCurrentIrql();
    LockHeld = Interrupt->m_SpinLock && *Interrupt->m_SpinLock != 0;
    return CallbackResult;
}

static VOID Test(const char *Name, PKINTERRUPT Object, KIRQL SynchronizeIrql, PKSPIN_LOCK Lock, KIRQL CallerIrql, KIRQL Expected)
{
    KIRQL OldIrql;
    BOOLEAN Result;

    memset(&Storage, 0, sizeof(Storage));
    Interrupt->m_Refcnt = 1;
    Interrupt->m_Globals = &Globals;
    Interrupt->m_Interrupt = Object;
    Interrupt->m_SynchronizeIrql = SynchronizeIrql;
    Interrupt->m_SpinLock = Lock ? Lock : &Interrupt->m_BuiltInSpinLock.Get();

    for (CallbackResult = FALSE; CallbackResult <= TRUE; CallbackResult++)
    {
        Callbacks = KernelCalls = 0;
        KeRaiseIrql(CallerIrql, &OldIrql);
        Result = Interrupt->Synchronize(Callback, &Callbacks);
        HOST_CHECK_MSG(KeGetCurrentIrql() == CallerIrql, "%s: returned at IRQL %d", Name, KeGetCurrentIrql());
        KeLowerIrql(OldIrql);
        HOST_CHECK_MSG(Callbacks == 1 && Result == CallbackResult, "%s: %u callbacks, result %d", Name, (unsigned)Callbacks, Result);
        HOST_CHECK_MSG(CallbackIrql == Expected, "%s: the callback ran at IRQL %d, not %d", Name, CallbackIrql, Expected);
        HOST_CHECK_MSG(LockHeld, "%s: the callback ran without the interrupt lock", Name);
        HOST_CHECK_MSG(!*Interrupt->m_SpinLock, "%s: the interrupt lock is still held", Name);
        HOST_CHECK(KernelCalls == (Object ? 1 : 0));
    }
}

int main(void)
{
    Test("connected", CONNECTED, TEST_DIRQL, NULL, PASSIVE_LEVEL, TEST_DIRQL);
    Test("not connected", NULL, TEST_DIRQL, NULL, PASSIVE_LEVEL, TEST_DIRQL);
    Test("not connected, called at DISPATCH_LEVEL", NULL, TEST_DIRQL, NULL, DISPATCH_LEVEL, TEST_DIRQL);
    Test("not connected, the driver's lock", NULL, TEST_DIRQL, &DriverLock, PASSIVE_LEVEL, TEST_DIRQL);
    Test("not connected, no resources yet", NULL, PASSIVE_LEVEL, NULL, PASSIVE_LEVEL, DISPATCH_LEVEL);
    TestPassive();
    return HOST_CHECK_DONE();
}
