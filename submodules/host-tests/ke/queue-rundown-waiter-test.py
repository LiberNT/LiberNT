# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     A queue run down while a thread is still setting up a wait on it lets that thread go with the queue's index, once
# COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
import argparse
import pathlib
import re
import sys
sys.dont_write_bytecode = True
import ke_timer_fixture as kt

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = pathlib.Path(args.root)
here = pathlib.Path(__file__).resolve().parent
src = kt.Sources(args.root)
src.text['syncobj.c'] = (root / 'ntos/ke/syncobj.c').read_text()
src.text['thrdctrl.c'] = (root / 'ntos/ke/thrdctrl.c').read_text()
src.text['workqueue.c'] = (root / 'ntos/ke/workqueue.c').read_text()

prelude = re.search(r"^prelude = r'''(.*?)'''\n", (here / 'dispatcher-smp-test.py').read_text(), re.S | re.M).group(1)
prelude = prelude.replace('typedef struct { volatile LONG CurrentCount; } KQUEUE, *PKQUEUE;',
                          'typedef struct { DISPATCHER_HEADER Header; LIST_ENTRY EntryListHead; volatile LONG CurrentCount; ULONG MaximumCount; LIST_ENTRY ThreadListHead; } KQUEUE, *PKQUEUE;')
prelude = prelude.replace('    PKQUEUE Queue;\n', '    PKQUEUE Queue;\n    LIST_ENTRY QueueListEntry;\n')
prelude = prelude.replace('#define SemaphoreObject 5\n', '#define SemaphoreObject 5\n#define QueueObject 4\n#define ASSERT_QUEUE(x) ((void)(x))\n')
prelude = prelude.replace('UCHAR Type, Signalling, Size, Inserted;', 'UCHAR Type; union { UCHAR Signalling; UCHAR Abandoned; }; UCHAR Size, Inserted;')
prelude = prelude.replace('static BOOLEAN RemoveEntryList(', 'static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h) { PLIST_ENTRY e = h->Flink; h->Flink = e->Flink; e->Flink->Blink = h; return e; }\nstatic BOOLEAN RemoveEntryList(')
prelude = prelude.replace('''static BOOLEAN KiArmThreadWaitTimer(PKTHREAD Thread, PLARGE_INTEGER Interval, KPROCESSOR_MODE WaitMode, PLARGE_INTEGER DueTime)
{
    (void)Thread; (void)Interval; (void)WaitMode; (void)DueTime;
    FAIL("a wait with a timeout");
}''', 'static BOOLEAN KiArmThreadWaitTimer(PKTHREAD Thread, PLARGE_INTEGER Interval, KPROCESSOR_MODE WaitMode, PLARGE_INTEGER DueTime);')
assert 'KiArmThreadWaitTimer(PKTHREAD Thread, PLARGE_INTEGER Interval, KPROCESSOR_MODE WaitMode, PLARGE_INTEGER DueTime);' in prelude
assert prelude.count('UCHAR Abandoned; }') == 2 and 'RemoveHeadList' in prelude
assert 'LIST_ENTRY ThreadListHead; } KQUEUE' in prelude and 'QueueListEntry' in prelude and 'QueueObject 4' in prelude
ke_x = src.text['ke_x.h']
macros = '\n'.join(re.findall(r'^#define (?:KxChain\w+|KI_WAIT_\w+)\b(?:[^\n]*\\\n)*[^\n]*', ke_x, re.M))

prelude += 'typedef BOOLEAN *PBOOLEAN;\n'
fixture = prelude + macros + '\n'
fixture += r'''
static PKTHREAD HoldThread;
static PVOID HoldObject;
static volatile LONG HoldArmed;
static sem_t AtWindow, Resume;

#define HOLD_COMMIT ((PVOID)0)
#define HOLD_ARM ((PVOID)1)
#define HOLD_EXIT ((PVOID)2)
#define HOLD_CONSUME ((PVOID)3)

static volatile LONG ApcArmed;
static NTSTATUS ApcInnerStatus;
static KEVENT ApcEvent;
NTSTATUS NTAPI KeWaitForSingleObject(PVOID, KWAIT_REASON, KPROCESSOR_MODE, BOOLEAN, PLARGE_INTEGER);

static void Rendezvous(void)
{
    sem_post(&AtWindow);
    while (sem_wait(&Resume) != 0) { }
}

/* Leaving the dispatcher is where a pending kernel APC runs: held there, or an APC that waits on its own is run there */
static void TestExitDispatcher(KIRQL Old)
{
    KiExitDispatcher(Old);
    if (CurrentThread != HoldThread)
        return;
    if (HoldObject == HOLD_EXIT && __atomic_exchange_n(&HoldArmed, 0, __ATOMIC_SEQ_CST))
        Rendezvous();
    if (__atomic_exchange_n(&ApcArmed, 0, __ATOMIC_SEQ_CST))
        ApcInnerStatus = KeWaitForSingleObject(&ApcEvent, Executive, KernelMode, FALSE, NULL);
}
#define KiExitDispatcher TestExitDispatcher

/* Between publishing its blocks and committing, the wait asks whether its stack may be swapped: the waiter is held there */
static BOOLEAN KiCheckThreadStackSwap(PKTHREAD Thread, KPROCESSOR_MODE WaitMode)
{
    (void)WaitMode;
    if (Thread == HoldThread && HoldObject == HOLD_COMMIT && __atomic_exchange_n(&HoldArmed, 0, __ATOMIC_SEQ_CST))
        Rendezvous();
    return FALSE;
}

/* Arming the timeout comes after the blocks are published: held there, the timer is then found already due */
static BOOLEAN KiArmThreadWaitTimer(PKTHREAD Thread, PLARGE_INTEGER Interval, KPROCESSOR_MODE WaitMode, PLARGE_INTEGER DueTime)
{
    (void)Interval; (void)WaitMode;
    if (Thread == HoldThread && HoldObject == HOLD_ARM && __atomic_exchange_n(&HoldArmed, 0, __ATOMIC_SEQ_CST))
    {
        Rendezvous();
        DueTime->QuadPart = 0;
        return FALSE;
    }
    if (Thread == HoldThread && HoldObject == HOLD_EXIT)
    {
        DueTime->QuadPart = 0;
        return FALSE;
    }
    FAIL("a timeout armed outside the held window");
}
'''
for name in ('KiAcquireDispatcherObject', 'KiReleaseDispatcherObject', 'KiAcquireFlagLock', 'KiReleaseFlagLock'):
    fixture += src.definition('ke_x.h', name)
for file, name in [('ke_x.h', 'KiAcquireThreadLock'), ('ke_x.h', 'KiReleaseThreadLock'),
                   ('ke_x.h', 'KiSatisfyMutantWait'), ('ke_x.h', 'KiSatisfyNonMutantWait'), ('ke_x.h', 'KiSatisfyObjectWait'),
                   ('ke_x.h', 'KiRecalculateDueTime'), ('ke_x.h', 'KiCheckAlertability'),
                   ('ke_x.h', 'KiIsKernelApcDeliverable'), ('ke_x.h', 'KxIsThreadWaitInterrupted'),
                   ('ke_x.h', 'KiBeginThreadWait'), ('ke_x.h', 'KxTryBeginThreadWait'), ('ke_x.h', 'KxExitDispatcherForRetry'),
                   ('ke_x.h', 'KxCommitThreadWait'),
                   ('dispatch.c', 'KiWaitBlockObject'), ('dispatch.c', 'KiThreadWaitBlock'), ('dispatch.c', 'KiThreadWaitBlockCount'), ('dispatch.c', 'KiUnlinkOneWaitBlock'),
                   ('dispatch.c', 'KiUnlinkWaitBlocks')]:
    fixture += src.definition(file, name)
for file, name in [('dispatch.c', 'KiEndThreadWait'), ('dispatch.c', 'KiUnwaitThread'),
                   ('dispatch.c', 'KiLockCommittedWaiter'), ('dispatch.c', 'KiUnlinkWaitBlock')] + [
                   ('dispatch.c', 'KiLockWaiterOrSatisfy'), ('dispatch.c', 'KiWaitTestEx')] + [
                   ('dispatch.c', 'KiWaitTest'),
                   ('ke_x.h', 'KxUnwaitThread'),
                   ('waitobj.c', 'KiIsObjectSignalled'), ('waitobj.c', 'KiSatisfyOwnWait')]:
    fixture += src.definition(file, name)
fixture += r'''
/* The scan looks at each object for its mutant limit first, under that object's lock: the waiter is held there when it reaches the designated one */
static BOOLEAN KiIsMutantAtLimit(PKMUTANT Object, PKTHREAD Thread)
{
    if (Thread == HoldThread && (PVOID)Object == HoldObject && __atomic_exchange_n(&HoldArmed, 0, __ATOMIC_SEQ_CST))
        Rendezvous();
    return ((Object->Header.Type & KOBJECT_TYPE_MASK) == MutantObject) &&
           (Object->OwnerThread == Thread) &&
           (Object->Header.SignalState == MINLONG);
}
'''
fixture += r'''
/* The scan's own take of a later signalled object: held there, a rundown comes after the waiter has claimed the wait */
static VOID TestSatisfyOwnWait(PKMUTANT Object, PKTHREAD Thread)
{
    if (Thread == HoldThread && HoldObject == HOLD_CONSUME && __atomic_exchange_n(&HoldArmed, 0, __ATOMIC_SEQ_CST))
        Rendezvous();
    KiSatisfyOwnWait(Object, Thread);
}
#define KiSatisfyOwnWait TestSatisfyOwnWait
'''
fixture += src.definition('waitobj.c', 'KiClaimOwnWait')
for file, name in [('waitobj.c', 'KiLockWaitObjects'), ('waitobj.c', 'KiUnlockWaitObjects'), ('waitobj.c', 'KiPublishWaitBlock'),
                   ('waitobj.c', 'KeWaitForSingleObject'), ('waitobj.c', 'KeWaitForMultipleObjects'),
                   ('syncobj.c', 'KiCompleteSignalling'), ('syncobj.c', 'KiSignalWaiters'), ('syncobj.c', 'KeSetEvent'),
                   ('workqueue.c', 'KeRundownQueue')]:
    fixture += src.definition(file, name)
fixture += r'''
#define KiAcquireApcLockRaiseToSynch(Thread, Handle) do { (Handle)->OldIrql = Irql; Irql = SYNCH_LEVEL; KiAcquireFlagLock(&(Thread)->ApcQueueLock); } while (0)
#define KiReleaseApcLockFromSynchLevel(Handle) KiReleaseFlagLock(&Thread->ApcQueueLock)
'''
fixture += src.definition('thrdctrl.c', 'KeAlertThread')
fixture += r'''
static KTHREAD Threads[2];
static KQUEUE Queue;
static KEVENT Gate, Other;
static KMUTANT LimitMutant;
static volatile LONG WaiterDone;
static NTSTATUS WaiterStatus;
static BOOLEAN WaiterSingle;
static WAIT_TYPE WaiterType;
static ULONG WaiterCount;
static PVOID WaiterObjects[2];
static PLARGE_INTEGER WaiterTimeout;

static void InitHeader(PDISPATCHER_HEADER Header, UCHAR Type, LONG State)
{
    Header->Lock = 0;
    Header->Type = Type;
    Header->SignalState = State;
    InitializeListHead(&Header->WaitListHead);
}

static void InitThread(PKTHREAD Thread)
{
    memset(Thread, 0, sizeof(*Thread));
    InitializeListHead(&Thread->MutantListHead);
    InitializeListHead(&Thread->ApcState.ApcListHead[KernelMode]);
    InitializeListHead(&Thread->ApcState.ApcListHead[UserMode]);
    Thread->WaitRegister.State = KI_WAIT_ABORTED;
    Thread->State = Running;
    InitHeader(&Thread->Timer.Header, EventNotificationObject, 0);
    Thread->WaitBlock[TIMER_WAIT_BLOCK].Thread = Thread;
    Thread->WaitBlock[TIMER_WAIT_BLOCK].Object = &Thread->Timer;
    sem_init(&Thread->Park, 0, 0);
}

static void *Waiter(void *Context)
{
    (void)Context;
    CurrentThread = &Threads[0];
    Irql = PASSIVE_LEVEL;
    if (WaiterSingle)
        WaiterStatus = KeWaitForSingleObject(WaiterObjects[0], Executive, KernelMode, TRUE, WaiterTimeout);
    else
        WaiterStatus = KeWaitForMultipleObjects(WaiterCount, WaiterObjects, WaiterType, Executive, KernelMode, TRUE,
                                                WaiterTimeout, NULL);
    __atomic_store_n(&WaiterDone, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

static BOOLEAN WaitDone(int Milliseconds)
{
    struct timespec Pause = { 0, 1000000 };
    for (int Step = 0; Step < Milliseconds; Step++)
    {
        if (__atomic_load_n(&WaiterDone, __ATOMIC_SEQ_CST))
            return TRUE;
        nanosleep(&Pause, NULL);
    }
    return __atomic_load_n(&WaiterDone, __ATOMIC_SEQ_CST);
}

/* Runs one wait with the rundown placed at the held point; a waiter left blocked is unwound by the gate if it waits for any of a set holding it, else by an alert */
static NTSTATUS Run(const char *Case, BOOLEAN Single, WAIT_TYPE Type, PVOID First, PVOID Second, PVOID Hold, BOOLEAN Timed,
                    BOOLEAN *Unwound)
{
    LARGE_INTEGER Timeout;
    pthread_t Thread;
    BOOLEAN Done;

    InitThread(&Threads[0]);
    InitThread(&Threads[1]);
    InitHeader(&Queue.Header, QueueObject, 0);
    InitializeListHead(&Queue.EntryListHead);
    InitializeListHead(&Queue.ThreadListHead);
    Queue.CurrentCount = 0;
    Queue.MaximumCount = 1;
    InitHeader(&Gate.Header, EventNotificationObject, 0);
    WaiterSingle = Single;
    WaiterType = Type;
    WaiterCount = Single ? 1 : 2;
    WaiterObjects[0] = First;
    WaiterObjects[1] = Second;
    Timeout.QuadPart = -10 * 1000 * 1000;
    WaiterTimeout = Timed ? &Timeout : NULL;
    WaiterDone = 0;
    WaiterStatus = -1;
    HoldThread = &Threads[0];
    HoldObject = Hold;
    HoldArmed = 1;
    sem_init(&AtWindow, 0, 0);
    sem_init(&Resume, 0, 0);

    CurrentThread = &Threads[1];
    Irql = PASSIVE_LEVEL;
    pthread_create(&Thread, NULL, Waiter, NULL);
    while (sem_wait(&AtWindow) != 0) { }

    if (Hold != HOLD_EXIT && Hold != HOLD_CONSUME)
    {
        CHECK(Threads[0].WaitRegister.State == KI_WAIT_IN_PROGRESS);
        CHECK(!IsListEmpty(&Queue.Header.WaitListHead));
    }
    CHECK(KeRundownQueue(&Queue) == NULL);
    CHECK(Queue.Header.Abandoned);
    sem_post(&Resume);

    Done = WaitDone(500);
    *Unwound = !Done;
    if (!Done)
    {
        if (!Single && Type == WaitAny && (First == &Gate || Second == &Gate))
            KeSetEvent(&Gate, 0, FALSE);
        else
            KeAlertThread(&Threads[0], KernelMode);
        CHECK(WaitDone(2000));
    }
    pthread_join(Thread, NULL);
    printf("%s: status %#x%s\n", Case, (unsigned)WaiterStatus, *Unwound ? " after unwinding" : "");
    CHECK(Threads[0].WaitRegister.State != KI_WAIT_COMMITTED);
    CHECK(IsListEmpty(&Queue.Header.WaitListHead));
    CHECK(IsListEmpty(&Gate.Header.WaitListHead));
    CHECK(IsListEmpty(&Other.Header.WaitListHead));
    return WaiterStatus;
}

static int Failures;

static void Expect(const char *Case, BOOLEAN Single, WAIT_TYPE Type, PVOID First, PVOID Second, PVOID Hold, BOOLEAN Timed,
                   NTSTATUS Expected, BOOLEAN ExpectUnwound)
{
    BOOLEAN Unwound;
    NTSTATUS Status = Run(Case, Single, Type, First, Second, Hold, Timed, &Unwound);

    if (Status != Expected || Unwound != ExpectUnwound)
    {
        printf("  expected %#x%s\n", (unsigned)Expected, ExpectUnwound ? " after unwinding" : " without unwinding");
        Failures++;
    }
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    InitHeader(&Other.Header, EventSynchronizationObject, 0);

    Expect("WaitAny, queue at index 0, held before commit", FALSE, WaitAny, &Queue, &Gate, HOLD_COMMIT, FALSE, STATUS_WAIT_0, FALSE);
    Expect("WaitAny, queue at index 1, held before commit", FALSE, WaitAny, &Gate, &Queue, HOLD_COMMIT, FALSE, STATUS_WAIT_0 + 1, FALSE);
    Expect("single-object wait, held before commit", TRUE, WaitAny, &Queue, NULL, HOLD_COMMIT, FALSE, STATUS_WAIT_0, FALSE);
    Expect("WaitAny, held where its timeout is found due", FALSE, WaitAny, &Queue, &Gate, HOLD_ARM, TRUE, STATUS_WAIT_0, FALSE);
    Expect("single-object wait, held where its timeout is found due", TRUE, WaitAny, &Queue, NULL, HOLD_ARM, TRUE, STATUS_WAIT_0, FALSE);

    InitHeader(&Other.Header, EventSynchronizationObject, 1);
    Expect("WaitAny, held before a later signalled object", FALSE, WaitAny, &Queue, &Other, &Other, FALSE, STATUS_WAIT_0, FALSE);
    if (Other.Header.SignalState != 1)
    {
        printf("  the later object was consumed as well\n");
        Failures++;
    }
    InitHeader(&Other.Header, EventSynchronizationObject, 0);

    Expect("WaitAll, held before commit", FALSE, WaitAll, &Queue, &Gate, HOLD_COMMIT, FALSE, STATUS_ALERTED, TRUE);

    InitHeader(&ApcEvent.Header, EventNotificationObject, 1);
    ApcInnerStatus = -1;
    ApcArmed = 1;
    Expect("WaitAny, queue at index 1, an APC waits again as the retry leaves the dispatcher", FALSE, WaitAny, &Gate, &Queue, HOLD_COMMIT, FALSE, STATUS_WAIT_0 + 1, FALSE);
    if (ApcArmed || ApcInnerStatus != STATUS_SUCCESS)
    {
        printf("  the inner wait did not run (armed %ld, status %#x)\n", (long)ApcArmed, (unsigned)ApcInnerStatus);
        Failures++;
    }
    ApcArmed = 0;

    InitHeader(&Other.Header, EventSynchronizationObject, 1);
    Expect("WaitAny, the later signalled object taken before the rundown", FALSE, WaitAny, &Queue, &Other, HOLD_CONSUME, FALSE, STATUS_WAIT_0 + 1, FALSE);
    if (Other.Header.SignalState != 0)
    {
        printf("  the later object was not consumed\n");
        Failures++;
    }
    InitHeader(&Other.Header, EventSynchronizationObject, 0);

    Expect("WaitAny, timeout found due before the rundown", FALSE, WaitAny, &Queue, &Gate, HOLD_EXIT, TRUE, STATUS_TIMEOUT, FALSE);
    Expect("single-object wait, timeout found due before the rundown", TRUE, WaitAny, &Queue, NULL, HOLD_EXIT, TRUE, STATUS_TIMEOUT, FALSE);

    /* Last: without the claim the scan raises the mutant limit, which ends the run */
    InitHeader(&LimitMutant.Header, MutantObject, MINLONG);
    LimitMutant.OwnerThread = &Threads[0];
    Expect("WaitAny, held at a later mutant at its limit", FALSE, WaitAny, &Queue, &LimitMutant, &LimitMutant, FALSE, STATUS_WAIT_0, FALSE);
    if (LimitMutant.Header.SignalState != MINLONG || LimitMutant.OwnerThread != &Threads[0])
    {
        printf("  the mutant changed\n");
        Failures++;
    }

    if (Failures)
        FAIL("%d queue rundown checks failed", Failures);
    printf("queue rundown waiter checks passed\n");
    return 0;
}
'''
kt.run('queue-rundown-waiter', fixture, args.cc)
