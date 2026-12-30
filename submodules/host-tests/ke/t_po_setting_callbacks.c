/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Power setting callbacks run one at a time, end before they are unregistered and are told the newest value last
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#include <ntoskrnl.h>
#include <hostrt.h>
#include <pthread.h>
#include <semaphore.h>

static pthread_mutex_t HostLock = PTHREAD_MUTEX_INITIALIZER;

static VOID AcquireLock(PKGUARDED_MUTEX Mutex);
static VOID ReleaseLock(PKGUARDED_MUTEX Mutex);

#undef KeAcquireGuardedMutex
#undef KeReleaseGuardedMutex
#define KeAcquireGuardedMutex AcquireLock
#define KeReleaseGuardedMutex ReleaseLock

static LONG Watchers, Values;
static POOL_TYPE ValuePool;
static SIZE_T ValueBytes;

static PVOID CountAllocate(POOL_TYPE Type, SIZE_T Size, ULONG Tag)
{
    if (Tag == 'cPoP')
        __atomic_add_fetch(&Watchers, 1, __ATOMIC_SEQ_CST);
    if (Tag == 'vPoP')
    {
        __atomic_add_fetch(&Values, 1, __ATOMIC_SEQ_CST);
        ValuePool = Type;
        ValueBytes = Size;
    }
    return ExAllocatePoolWithTag(Type, Size, Tag);
}

static VOID CountFree(PVOID Block, ULONG Tag)
{
    if (Tag == 'cPoP')
        __atomic_sub_fetch(&Watchers, 1, __ATOMIC_SEQ_CST);
    if (Tag == 'vPoP')
        __atomic_sub_fetch(&Values, 1, __ATOMIC_SEQ_CST);
    ExFreePoolWithTag(Block, Tag);
}

#define ExAllocatePoolWithTag CountAllocate
#define ExFreePoolWithTag CountFree
#include "ntos/po/posystem.c"

typedef enum { Nothing, Hold, Unregister, SetNewer, SetAndUnregister, UnregisterOther } DEED;

typedef struct _WATCH
{
    LPCGUID Guid;
    struct _WATCH *Other;
    DEED Deed;
    PVOID Handle;
    ULONG Calls;
    ULONG Running;
    ULONG Last;
    NTSTATUS Status;
} WATCH;

static const GUID Setting = { 0x7b1e3a52, 0x0c4d, 0x4f1e, { 0x9a, 0x10, 0x5d, 0x2f, 0x6c, 0x33, 0x81, 0x07 } };
static const GUID OtherSetting = { 0x7b1e3a52, 0x0c4d, 0x4f1e, { 0x9a, 0x10, 0x5d, 0x2f, 0x6c, 0x33, 0x81, 0x08 } };
static const GUID UnsetSetting = { 0x7b1e3a52, 0x0c4d, 0x4f1e, { 0x9a, 0x10, 0x5d, 0x2f, 0x6c, 0x33, 0x81, 0x09 } };
static const GUID LongSetting = { 0x7b1e3a52, 0x0c4d, 0x4f1e, { 0x9a, 0x10, 0x5d, 0x2f, 0x6c, 0x33, 0x81, 0x0a } };
static WATCH First, Second, Source;
static sem_t InCallback, Leave;
static ULONG Waits;
static BOOLEAN LeaveOnWait;
static BOOLEAN Mutual;
static pthread_t Workers[64];
static ULONG WorkerCount, Drained;
static __thread BOOLEAN Changing;
static __thread ULONG Releases;
static ULONG RunningCalls;
static BOOLEAN StartSecondOnWait;
static __thread BOOLEAN SecondStarted;
static BOOLEAN WorkerHeld, StartWorkerOnWait;
static sem_t StartWorker;
static __thread BOOLEAN SecondWaiter;
static BOOLEAN ChangeOnWait;
static pthread_t UnregisterThread;
static sem_t SecondWaits;
static void *UnregisterSecond(void *Unused);

static VOID AcquireLock(PKGUARDED_MUTEX Mutex)
{
    pthread_mutex_lock(&HostLock);
    Mutex->Owner = KeGetCurrentThread();
}

/* A thread can be suspended where the kernel lets go of its guarded mutex, so a value and who has to be told change under one hold */
static VOID ReleaseLock(PKGUARDED_MUTEX Mutex)
{
    Releases++;
    Mutex->Owner = NULL;
    pthread_mutex_unlock(&HostLock);
}

VOID NTAPI PopNoteDisplayCallback(PVOID Routine) { }

static ULONG DisplayTurnedOn, DisplayKeptOn;
static ULONG KeepOn;

VOID NTAPI PopNoteDisplayActivity(EXECUTION_STATE Reason, BOOLEAN TurnOn)
{
    HOST_CHECK(Reason == ES_DISPLAY_REQUIRED);
    if (TurnOn) DisplayTurnedOn++; else DisplayKeptOn++;
}

VOID NTAPI PoSetSystemState(EXECUTION_STATE Flags) { HOST_CHECK(!(Flags & ES_CONTINUOUS)); }
PVOID NTAPI PoRegisterSystemState(PVOID StateHandle, EXECUTION_STATE Flags) { KeepOn = Flags; return &KeepOn; }
EXECUTION_STATE NTAPI PopQuerySystemState(PVOID StateHandle) { return StateHandle != NULL ? KeepOn : 0; }
BOOLEAN NTAPI MmIsSessionAddress(PVOID Address) { return FALSE; }

static void *RunWork(void *Item)
{
    PWORK_QUEUE_ITEM WorkItem = Item;

    if (WorkerHeld)
        sem_wait(&StartWorker);
    WorkItem->WorkerRoutine(WorkItem->Parameter);
    return NULL;
}

VOID ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType)
{
    HOST_CHECK_MSG(QueueType == DelayedWorkQueue, "driver callbacks can block queue %u", (unsigned)QueueType);
    HOST_CHECK(WorkerCount - Drained < RTL_NUMBER_OF(Workers));
    pthread_create(&Workers[WorkerCount++ % RTL_NUMBER_OF(Workers)], NULL, RunWork, WorkItem);
}

static VOID Drain(VOID)
{
    while (Drained != WorkerCount)
        pthread_join(Workers[Drained++ % RTL_NUMBER_OF(Workers)], NULL);
}

static NTSTATUS SetFor(LPCGUID Guid, SYSTEM_POWER_CONDITION Condition, ULONG Value);
static NTSTATUS Set(ULONG Value);

/* The waiter lets the held callback go on, so a wait is what ends it */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PRKEVENT Event = Object;

    HOST_CHECK(Timeout == NULL && !Alertable);
    if (__atomic_add_fetch(&Waits, 1, __ATOMIC_SEQ_CST) == 2 && Mutual)
    {
        HOST_CHECK_MSG(FALSE, "two callbacks that unregister each other wait for each other");
        exit(HOST_CHECK_DONE());
    }
    if (LeaveOnWait)
    {
        LeaveOnWait = FALSE;
        sem_post(&Leave);
    }
    if (SecondWaiter)
        sem_post(&SecondWaits);
    if (ChangeOnWait)
    {
        ChangeOnWait = FALSE;
        HOST_CHECK(Set(9) == STATUS_SUCCESS);
        First.Deed = Hold;
        sem_post(&Leave);
        sem_wait(&InCallback);
        LeaveOnWait = TRUE;
    }
    if (StartWorkerOnWait)
    {
        StartWorkerOnWait = FALSE;
        First.Deed = Hold;
        HOST_CHECK(Set(6) == STATUS_SUCCESS);
        sem_post(&StartWorker);
        sem_wait(&InCallback);
        HOST_CHECK_MSG(Event->Header.SignalState != 0, "waits for a call that is not among the ones it waits for");
        if (Event->Header.SignalState == 0)
            exit(HOST_CHECK_DONE());
    }
    if (SecondStarted)
    {
        HOST_CHECK_MSG(FALSE, "waits for a later change as well");
        exit(HOST_CHECK_DONE());
    }
    if (StartSecondOnWait)
    {
        StartSecondOnWait = FALSE;
        SecondStarted = TRUE;
        Second.Deed = Hold;
        HOST_CHECK(SetFor(&OtherSetting, PoAc, 9) == STATUS_SUCCESS);
        sem_post(&Leave);
        sem_wait(&InCallback);
        HOST_CHECK(Set(8) == STATUS_SUCCESS);
        pthread_create(&UnregisterThread, NULL, UnregisterSecond, NULL);
        sem_wait(&SecondWaits);
        HOST_CHECK_MSG(Event->Header.SignalState != 0, "one waiter took the wake-up of another");
        if (Event->Header.SignalState == 0)
            exit(HOST_CHECK_DONE());
    }
    while (__atomic_load_n(&Event->Header.SignalState, __ATOMIC_ACQUIRE) == 0)
        sched_yield();
    return STATUS_SUCCESS;
}

static NTSTATUS SetFor(LPCGUID Guid, SYSTEM_POWER_CONDITION Condition, ULONG Value)
{
    BOOLEAN Before = Changing;
    ULONG ReleasesBefore = Releases;
    NTSTATUS Status;

    Changing = TRUE;
    Status = PopSetPowerSettingValue(Guid, Condition, &Value, sizeof(Value));
    Changing = Before;
    HOST_CHECK_MSG(Releases == ReleasesBefore + 1, "suspended between a value and telling it");
    return Status;
}

static VOID SetSource(SYSTEM_POWER_CONDITION NewSource)
{
    ULONG ReleasesBefore = Releases;
    ULONG Value;

    Changing = TRUE;
    PopSetPowerSource(NewSource);
    Changing = FALSE;
    HOST_CHECK_MSG(Releases == ReleasesBefore + 1, "the source and the setting do not change together");
    HOST_CHECK(PopQueryPowerSource() == NewSource);
    HOST_CHECK(PopReadPowerSetting(&GUID_ACDC_POWER_SOURCE, &Value, sizeof(Value)) && Value == (ULONG)NewSource);
}

static NTSTATUS Set(ULONG Value)
{
    return SetFor(&Setting, PoAc, Value);
}

static NTSTATUS NTAPI Callback(LPCGUID Guid, PVOID Value, ULONG Length, PVOID Context)
{
    WATCH *Watch = Context;
    DEED Deed = Watch->Deed;

    HOST_CHECK(IsEqualGUID(Guid, Watch->Guid) && Length == sizeof(ULONG));
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK_MSG(!Changing, "a callback on the thread that changed the value");
    HOST_CHECK_MSG(RunningCalls++ == 0, "two callbacks at the same time");
    Watch->Calls++;
    HOST_CHECK_MSG(Watch->Running++ == 0, "two calls of one callback at the same time");
    Watch->Last = *(PULONG)Value;
    Watch->Deed = Nothing;
    if (Deed == Hold)
    {
        sem_post(&InCallback);
        sem_wait(&Leave);
        HOST_CHECK_MSG(*(PULONG)Value == Watch->Last, "the value changed under a running callback");
    }
    else if (Deed == Unregister)
    {
        Watch->Status = PoUnregisterPowerSettingCallback(Watch->Handle);
    }
    else if (Deed == SetNewer)
    {
        HOST_CHECK(Set(*(PULONG)Value + 1) == STATUS_SUCCESS);
    }
    else if (Deed == SetAndUnregister)
    {
        HOST_CHECK(Set(*(PULONG)Value + 1) == STATUS_SUCCESS);
        Watch->Status = PoUnregisterPowerSettingCallback(Watch->Handle);
    }
    else if (Deed == UnregisterOther)
    {
        sem_post(&InCallback);
        sem_wait(&Leave);
        Watch->Status = PoUnregisterPowerSettingCallback(Watch->Other->Handle);
    }
    Watch->Running--;
    RunningCalls--;
    /* What a driver does to its buffer stays its own business */
    *(PULONG)Value = 0xDEAD;
    return STATUS_SUCCESS;
}

static void *SetSeven(void *Unused)
{
    HOST_CHECK(Set(7) == STATUS_SUCCESS);
    return NULL;
}

static void *RegisterFirst(void *Unused)
{
    HOST_CHECK(PoRegisterPowerSettingCallback(NULL, &Setting, Callback, &First, &First.Handle) == STATUS_SUCCESS);
    return NULL;
}

static VOID Begin(BOOLEAN Both)
{
    HOST_CHECK(IsListEmpty(&PopSettingWatchers) && IsListEmpty(&PopPendingWatchers));
    HOST_CHECK(Set(1) == STATUS_SUCCESS);
    RtlZeroMemory(&First, sizeof(First));
    First.Guid = &Setting;
    RtlZeroMemory(&Second, sizeof(Second));
    Second.Guid = &Setting;
    Waits = 0;
    HOST_CHECK(PoRegisterPowerSettingCallback(NULL, &Setting, Callback, &First, &First.Handle) == STATUS_SUCCESS);
    Drain();
    HOST_CHECK(First.Calls == 1 && First.Last == 1);
    if (Both)
        HOST_CHECK(PoRegisterPowerSettingCallback(NULL, &Setting, Callback, &Second, &Second.Handle) == STATUS_SUCCESS);
    Drain();
}

static VOID End(WATCH *Watch)
{
    HOST_CHECK(PoUnregisterPowerSettingCallback(Watch->Handle) == STATUS_SUCCESS);
    HOST_CHECK(PoUnregisterPowerSettingCallback(Watch->Handle) == STATUS_INVALID_PARAMETER);
}

/* Unregisters a callback another thread is in */
static VOID UnregisterRunning(void *(*Run)(void *), PCSTR What)
{
    pthread_t Thread;
    ULONG Calls;

    Waits = 0;
    First.Deed = Hold;
    pthread_create(&Thread, NULL, Run, NULL);
    sem_wait(&InCallback);
    Calls = First.Calls;
    HOST_CHECK(Set(8) == STATUS_SUCCESS);
    LeaveOnWait = TRUE;
    HOST_CHECK(PoUnregisterPowerSettingCallback(First.Handle) == STATUS_SUCCESS);
    HOST_CHECK_MSG(First.Running == 0, "%s: the callback still runs after it was unregistered", What);
    HOST_CHECK(Waits != 0);
    if (LeaveOnWait)
    {
        LeaveOnWait = FALSE;
        sem_post(&Leave);
    }
    pthread_join(Thread, NULL);
    Drain();
    HOST_CHECK(Set(9) == STATUS_SUCCESS);
    Drain();
    HOST_CHECK_MSG(First.Calls == Calls, "%s: called after it was unregistered", What);
    HOST_CHECK(PoUnregisterPowerSettingCallback(First.Handle) == STATUS_INVALID_PARAMETER);
}

static void *SetOther(void *Unused)
{
    HOST_CHECK(SetFor(&OtherSetting, PoAc, 7) == STATUS_SUCCESS);
    sem_post(&InCallback);
    return NULL;
}

/* Windows 11 makes one call after another, so the second callback has not started and is never called again */
static VOID UnregisterEachOther(VOID)
{
    pthread_t Threads[2];

    HOST_CHECK(SetFor(&OtherSetting, PoAc, 1) == STATUS_SUCCESS);
    Begin(FALSE);
    Second.Guid = &OtherSetting;
    HOST_CHECK(PoRegisterPowerSettingCallback(NULL, &OtherSetting, Callback, &Second, &Second.Handle) == STATUS_SUCCESS);
    Drain();
    First.Other = &Second;
    Second.Other = &First;
    First.Deed = Second.Deed = UnregisterOther;
    Mutual = TRUE;
    pthread_create(&Threads[0], NULL, SetSeven, NULL);
    sem_wait(&InCallback);
    pthread_create(&Threads[1], NULL, SetOther, NULL);
    sem_wait(&InCallback);
    sem_post(&Leave);
    sem_post(&Leave);
    pthread_join(Threads[0], NULL);
    pthread_join(Threads[1], NULL);
    Drain();
    Mutual = FALSE;
    HOST_CHECK(First.Status == STATUS_SUCCESS && First.Calls == 2);
    HOST_CHECK(Second.Deed == UnregisterOther && Second.Calls == 1);
    HOST_CHECK(PoUnregisterPowerSettingCallback(Second.Handle) == STATUS_INVALID_PARAMETER);
    End(&First);
    sem_wait(&Leave);
}

static void *UnregisterSecond(void *Unused)
{
    SecondWaiter = TRUE;
    HOST_CHECK(PoUnregisterPowerSettingCallback(Second.Handle) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Second.Running == 0, "the second callback still runs after it was unregistered");
    return NULL;
}

/* A wait covers the changes made before it, whatever another callback and another waiter do meanwhile */
static VOID WaitForCalls(VOID)
{
    Begin(FALSE);
    HOST_CHECK(SetFor(&OtherSetting, PoAc, 1) == STATUS_SUCCESS);
    Second.Guid = &OtherSetting;
    HOST_CHECK(PoRegisterPowerSettingCallback(NULL, &OtherSetting, Callback, &Second, &Second.Handle) == STATUS_SUCCESS);
    PopWaitForSettingCalls();
    HOST_CHECK(Second.Calls == 1 && Second.Last == 1);
    Drain();
    PopWaitForSettingCalls();

    First.Deed = Hold;
    HOST_CHECK(Set(7) == STATUS_SUCCESS);
    sem_wait(&InCallback);
    StartSecondOnWait = TRUE;
    PopWaitForSettingCalls();
    HOST_CHECK(First.Last == 7 && First.Running == 0);
    HOST_CHECK(Second.Running == 1);
    SecondStarted = FALSE;
    sem_post(&Leave);
    pthread_join(UnregisterThread, NULL);
    Drain();
    HOST_CHECK(First.Last == 8);
    End(&First);
    HOST_CHECK(IsListEmpty(&PopSettingWaiters) && PopCalledWatcher == NULL && !PopSettingWorkQueued);
}

/* The value changes again while a wait is under way, and the call that is still to come was asked for before the wait */
static VOID WaitWhileChanging(VOID)
{
    Begin(FALSE);
    First.Deed = Hold;
    HOST_CHECK(Set(7) == STATUS_SUCCESS);
    sem_wait(&InCallback);
    HOST_CHECK(Set(8) == STATUS_SUCCESS);
    ChangeOnWait = TRUE;
    PopWaitForSettingCalls();
    HOST_CHECK(!ChangeOnWait);
    HOST_CHECK_MSG(!LeaveOnWait && First.Running == 0, "a later change of the value ended the wait too early");
    if (LeaveOnWait)
    {
        LeaveOnWait = FALSE;
        sem_post(&Leave);
    }
    Drain();
    HOST_CHECK(First.Calls == 3 && First.Last == 9);
    End(&First);
}

/* The calls are held while the same value is set again and a marker after it, so nothing hides behind the marker */
static VOID SetEqualWhileHeld(VOID)
{
    HOST_CHECK(SetFor(&OtherSetting, PoAc, 1) == STATUS_SUCCESS);
    Begin(FALSE);
    Second.Guid = &OtherSetting;
    HOST_CHECK(PoRegisterPowerSettingCallback(NULL, &OtherSetting, Callback, &Second, &Second.Handle) == STATUS_SUCCESS);
    Drain();
    HOST_CHECK(Set(2) == STATUS_SUCCESS);
    Drain();
    HOST_CHECK(First.Calls == 2 && Second.Calls == 1);
    Second.Deed = Hold;
    HOST_CHECK(SetFor(&OtherSetting, PoAc, 2) == STATUS_SUCCESS);
    sem_wait(&InCallback);
    HOST_CHECK(Set(2) == STATUS_SUCCESS);
    HOST_CHECK(SetFor(&OtherSetting, PoAc, 3) == STATUS_SUCCESS);
    sem_post(&Leave);
    Drain();
    HOST_CHECK(Second.Calls == 3 && Second.Last == 3);
    HOST_CHECK_MSG(First.Calls == 2, "told of a value that did not change while another call was held");
    End(&First);
    End(&Second);
}

static ULONG64 LongValue;
static ULONG LongLength;

static NTSTATUS NTAPI LongCallback(LPCGUID Guid, PVOID Value, ULONG Length, PVOID Context)
{
    HOST_CHECK(IsEqualGUID(Guid, &LongSetting));
    LongLength = Length;
    if (Length == sizeof(LongValue))
        LongValue = *(PULONG64)Value;
    return STATUS_SUCCESS;
}

static VOID LongValues(VOID)
{
    ULONG64 Value = 0x1122334455667788ULL;
    PVOID Handle;

    HOST_CHECK(PopSetPowerSettingValue(&LongSetting, PoAc, &Value, sizeof(Value)) == STATUS_SUCCESS);
    HOST_CHECK(PoRegisterPowerSettingCallback(NULL, &LongSetting, LongCallback, NULL, &Handle) == STATUS_SUCCESS);
    Drain();
    HOST_CHECK_MSG(LongLength == sizeof(Value) && LongValue == Value, "told %u bytes, 0x%llx", (unsigned)LongLength, (unsigned long long)LongValue);
    Value = 0x99AABBCCDDEEFF00ULL;
    HOST_CHECK(PopSetPowerSettingValue(&LongSetting, PoAc, &Value, sizeof(Value)) == STATUS_SUCCESS);
    Drain();
    HOST_CHECK_MSG(LongLength == sizeof(Value) && LongValue == Value, "told %u bytes, 0x%llx", (unsigned)LongLength, (unsigned long long)LongValue);
    HOST_CHECK(PoUnregisterPowerSettingCallback(Handle) == STATUS_SUCCESS);
}

/* The setting has no value, so its watcher is not called and the wait ends without a call */
static VOID WaitWithoutCall(VOID)
{
    Begin(FALSE);
    Second.Guid = &UnsetSetting;
    WorkerHeld = TRUE;
    HOST_CHECK(PoRegisterPowerSettingCallback(NULL, &UnsetSetting, Callback, &Second, &Second.Handle) == STATUS_SUCCESS);
    StartWorkerOnWait = TRUE;
    PopWaitForSettingCalls();
    WorkerHeld = FALSE;
    HOST_CHECK(Second.Calls == 0 && First.Running == 1);
    sem_post(&Leave);
    Drain();
    End(&First);
    End(&Second);
}

/* A caller stores the power source like any other value, until the kernel tells the source again */
static VOID StoreSource(VOID)
{
    RtlZeroMemory(&Source, sizeof(Source));
    Source.Guid = &GUID_ACDC_POWER_SOURCE;
    HOST_CHECK(PoRegisterPowerSettingCallback(NULL, &GUID_ACDC_POWER_SOURCE, Callback, &Source, &Source.Handle) == STATUS_SUCCESS);
    HOST_CHECK(SetFor(&GUID_ACDC_POWER_SOURCE, PoAc, 5) == STATUS_SUCCESS);
    Drain();
    HOST_CHECK(PopQueryPowerSource() == PoAc && Source.Last == 5);
    SetSource(PoAc);
    Drain();
    HOST_CHECK_MSG(Source.Last == PoAc, "still told source %u", (unsigned)Source.Last);
    End(&Source);
}

static VOID SetFromCallers(VOID)
{
    static ULONG Storage[1024];
    PSET_POWER_SETTING_VALUE Input = (PSET_POWER_SETTING_VALUE)Storage;
    ULONG Header = FIELD_OFFSET(SET_POWER_SETTING_VALUE, Data);

    Input->Version = POWER_SETTING_VALUE_VERSION;
    Input->Guid = Setting;
    Input->PowerCondition = PoAc;
    Input->DataLength = 1025;
    HOST_CHECK(PopSetPowerSettingValueFromCaller(Input, Header + 1025, UserMode) == STATUS_ACCESS_DENIED);
    HOST_CHECK(PopSetPowerSettingValueFromCaller(Input, Header + 1025, KernelMode) == STATUS_SUCCESS);
    HOST_CHECK_MSG(ValueBytes >= FIELD_OFFSET(POP_SETTING_VALUE, Data) + 1032 + 1025, "no room for the copy that callbacks get");
    HOST_CHECK_MSG(ValuePool == NonPagedPool, "a long value is compared under the lock and can be paged out");
    HOST_CHECK(PopSetPowerSettingValueFromCaller(Input, Header + 1024, KernelMode) == STATUS_INVALID_PARAMETER);
    Input->DataLength = 1024;
    HOST_CHECK(PopSetPowerSettingValueFromCaller(Input, Header + 1024, UserMode) == STATUS_SUCCESS);
    HOST_CHECK_MSG(ValuePool == NonPagedPool, "a value the kernel reads during a resume can be paged out");
    Input->Guid = GUID_ACDC_POWER_SOURCE;
    Input->DataLength = sizeof(ULONG);
    HOST_CHECK(PopSetPowerSettingValueFromCaller(Input, Header + sizeof(ULONG), UserMode) == STATUS_ACCESS_DENIED);
    *(PULONG)Input->Data = PoDc;
    HOST_CHECK(PopSetPowerSettingValueFromCaller(Input, Header + sizeof(ULONG), KernelMode) == STATUS_SUCCESS);
    HOST_CHECK_MSG(PopQueryPowerSource() == PoAc, "a caller switched the power source");

    /* The power source changes without new memory */
    HostPoolFailAfter = 0;
    SetSource(PoDc);
    SetSource(PoAc);
    HOST_CHECK(HostPoolFailAfter == 0);
    HostPoolFailAfter = -1;
}

/* Only a display requirement that is not to stand turns the display on */
static VOID RequireDisplay(VOID)
{
    EXECUTION_STATE Was;

    HOST_CHECK(NtSetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED, &Was) == STATUS_SUCCESS);
    HOST_CHECK(Was == ES_CONTINUOUS && KeepOn == ES_DISPLAY_REQUIRED);
    HOST_CHECK_MSG(DisplayTurnedOn == 0 && DisplayKeptOn == 1, "a standing requirement turns the display on");
    HOST_CHECK(NtSetThreadExecutionState(ES_CONTINUOUS, &Was) == STATUS_SUCCESS);
    HOST_CHECK(Was == (ES_CONTINUOUS | ES_DISPLAY_REQUIRED) && KeepOn == 0);
    HOST_CHECK(NtSetThreadExecutionState(ES_SYSTEM_REQUIRED, &Was) == STATUS_SUCCESS);
    HOST_CHECK(DisplayTurnedOn == 0 && DisplayKeptOn == 1);
    HOST_CHECK(NtSetThreadExecutionState(ES_DISPLAY_REQUIRED, &Was) == STATUS_SUCCESS);
    HOST_CHECK(DisplayTurnedOn == 1 && DisplayKeptOn == 1);
}

/* One setting more than there is room for */
static VOID FillSettings(VOID)
{
    GUID Guid = Setting;

    while (PopCachedSettingCount < POP_MAX_CACHED_POWER_SETTINGS)
    {
        Guid.Data1++;
        HOST_CHECK(SetFor(&Guid, PoAc, 1) == STATUS_SUCCESS);
    }
    Guid.Data1++;
    HOST_CHECK(SetFor(&Guid, PoAc, 1) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Set(3) == STATUS_SUCCESS);
}

/* Every value left is stored somewhere, and nobody else holds on to it */
static VOID CheckReferences(VOID)
{
    LONG Stored = 0, Sources = 0;
    ULONG Index, Condition;
    PPOP_SETTING_VALUE Value;

    for (Index = 0; Index < PopCachedSettingCount; Index++)
    {
        for (Condition = 0; Condition < PoConditionMaximum; Condition++)
        {
            Value = PopCachedSettings[Index].Value[Condition];
            if (Value == PopSourceValues[PoAc])
                Sources++;
            else if (Value != NULL)
            {
                HOST_CHECK(Value->References == 1);
                Stored++;
            }
        }
    }
    HOST_CHECK(PopSourceValues[PoAc]->References == Sources + 1 && PopSourceValues[PoDc]->References == 1);
    HOST_CHECK_MSG(Values == Stored + 2, "%d values are left, %d are stored", (int)Values, (int)Stored + 2);
}

int main(void)
{
    pthread_t Thread;

    sem_init(&InCallback, 0, 0);
    sem_init(&Leave, 0, 0);
    sem_init(&SecondWaits, 0, 0);
    sem_init(&StartWorker, 0, 0);
    HOST_CHECK(PopInitializeEventSupport());

    Begin(FALSE);
    UnregisterRunning(SetSeven, "a changed value");

    /* The first call can still run when another thread already has the handle */
    HOST_CHECK(Set(1) == STATUS_SUCCESS);
    RtlZeroMemory(&First, sizeof(First));
    First.Guid = &Setting;
    UnregisterRunning(RegisterFirst, "the first call");

    /* A callback takes itself away without waiting for itself */
    Begin(FALSE);
    First.Deed = Unregister;
    HOST_CHECK(Set(2) == STATUS_SUCCESS);
    Drain();
    HOST_CHECK(First.Status == STATUS_SUCCESS && First.Calls == 2 && Waits == 0);

    Begin(FALSE);
    First.Deed = SetAndUnregister;
    HOST_CHECK(Set(2) == STATUS_SUCCESS);
    Drain();
    HOST_CHECK(First.Status == STATUS_SUCCESS && First.Calls == 2 && Waits == 0);

    /* Nobody is told of a value that did not change */
    Begin(TRUE);
    HOST_CHECK(Set(2) == STATUS_SUCCESS);
    Drain();
    HOST_CHECK(First.Calls == 2 && Second.Calls == 2 && Second.Last == 2);
    HOST_CHECK(Set(2) == STATUS_SUCCESS);
    Drain();
    HOST_CHECK(First.Calls == 2 && Second.Calls == 2);
    End(&First);
    End(&Second);
    HOST_CHECK(Waits == 0);
    SetEqualWhileHeld();

    /* An older value waits in the first callback while a newer one is told to both */
    Begin(TRUE);
    First.Deed = Hold;
    pthread_create(&Thread, NULL, SetSeven, NULL);
    sem_wait(&InCallback);
    HOST_CHECK(Set(8) == STATUS_SUCCESS);
    HOST_CHECK(Second.Calls == 1);
    sem_post(&Leave);
    pthread_join(Thread, NULL);
    Drain();
    HOST_CHECK_MSG(First.Last == 8, "the first callback was told %u last", (unsigned)First.Last);
    HOST_CHECK_MSG(Second.Last == 8, "the second callback was told %u last", (unsigned)Second.Last);
    HOST_CHECK(First.Calls == 3 && Second.Calls == 2);
    End(&First);
    End(&Second);

    /* The first call at registration can be the older value as well */
    HOST_CHECK(Set(1) == STATUS_SUCCESS);
    RtlZeroMemory(&First, sizeof(First));
    First.Guid = &Setting;
    First.Deed = Hold;
    pthread_create(&Thread, NULL, RegisterFirst, NULL);
    sem_wait(&InCallback);
    HOST_CHECK(Set(8) == STATUS_SUCCESS);
    sem_post(&Leave);
    pthread_join(Thread, NULL);
    Drain();
    HOST_CHECK(First.Last == 8 && First.Running == 0);
    End(&First);

    /* The power source changes while a callback runs */
    Begin(TRUE);
    HOST_CHECK(SetFor(&Setting, PoDc, 20) == STATUS_SUCCESS);
    Drain();
    HOST_CHECK(First.Calls == 1 && Second.Calls == 1);
    First.Deed = Hold;
    pthread_create(&Thread, NULL, SetSeven, NULL);
    sem_wait(&InCallback);
    SetSource(PoDc);
    sem_post(&Leave);
    pthread_join(Thread, NULL);
    Drain();
    HOST_CHECK_MSG(First.Last == 20 && Second.Last == 20, "told %u and %u last on battery, not 20", (unsigned)First.Last, (unsigned)Second.Last);
    SetSource(PoAc);
    Drain();
    HOST_CHECK(First.Last == 7 && Second.Last == 7);
    First.Calls = Second.Calls = 0;
    HOST_CHECK(SetFor(&GUID_ACDC_POWER_SOURCE, PoAc, PoAc) == STATUS_SUCCESS);
    Drain();
    HOST_CHECK_MSG(First.Calls == 0 && Second.Calls == 0, "told again although the power source stays");
    End(&First);
    End(&Second);

    /* A callback that changes its own setting */
    Begin(TRUE);
    First.Deed = SetNewer;
    HOST_CHECK(Set(4) == STATUS_SUCCESS);
    Drain();
    HOST_CHECK_MSG(First.Last == 5 && Second.Last == 5, "told %u and %u last, not 5", (unsigned)First.Last, (unsigned)Second.Last);
    End(&First);
    End(&Second);
    WaitForCalls();
    WaitWhileChanging();
    LongValues();
    WaitWithoutCall();
    UnregisterEachOther();
    StoreSource();
    SetFromCallers();
    RequireDisplay();
    FillSettings();
    CheckReferences();
    HOST_CHECK(IsListEmpty(&PopSettingWatchers) && IsListEmpty(&PopPendingWatchers));
    HOST_CHECK_MSG(Watchers == 0, "%d registrations were never freed", (int)Watchers);
    return HOST_CHECK_DONE();
}
