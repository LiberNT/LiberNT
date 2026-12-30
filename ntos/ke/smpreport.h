/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Record lock dependencies and queue inconsistencies for deferred reporting
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

typedef struct
{
    volatile LONG Calls;
    volatile LONG Delayed;
} KI_JITTER_COUNTER;

static KI_JITTER_COUNTER KiJitterCounters[KiJitterCount];
static ULONG KiJitterSeed;

static ULONG
KiParseJitterSeed(PCSTR Value)
{
    ULONG Seed = 0;

    if (!Value)
        return 0;

    while (*Value >= '0' && *Value <= '9')
    {
        ULONG Digit = *Value++ - '0';
        if (Seed > (MAXULONG - Digit) / 10)
            return 0;
        Seed = Seed * 10 + Digit;
    }
    return (!*Value || *Value == ' ' || *Value == '/') ? Seed : 0;
}

VOID
KiConfigureSmpJitter(PCSTR Value)
{
    ULONG Seed = KiParseJitterSeed(Value);

    if (Value && !Seed)
        DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "[SMP] Invalid SMPJITTER seed, delays disabled\n");
    if (Seed)
        DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "[SMP] Jitter seed=%lu\n", Seed);
    WriteULongRelease(&KiJitterSeed, Seed);
}

static ULONG
KiJitterLength(ULONG Seed, KI_JITTER_SITE Site, ULONG Sequence)
{
    ULONG Bits = Seed ^ ((ULONG)Site + 1) * 0x9e3779b9u ^ Sequence * 0x85ebca6bu;

    Bits ^= Bits << 13;
    Bits ^= Bits >> 17;
    Bits ^= Bits << 5;
    return (Bits & 15) ? 0 : 1 + ((Bits >> 8) & 63);
}

VOID
KiSmpJitter(KI_JITTER_SITE Site)
{
    ULONG Seed = ReadULongAcquire(&KiJitterSeed);
    ULONG Sequence, Delay;

    if (!Seed || (Site < KiJitterFirstRaised && KeGetCurrentIrql() != PASSIVE_LEVEL))
        return;

    ASSERT((ULONG)Site < KiJitterCount);
    Sequence = (ULONG)InterlockedIncrement(&KiJitterCounters[Site].Calls);
    Delay = KiJitterLength(Seed, Site, Sequence);
    if (Delay)
    {
        InterlockedIncrement(&KiJitterCounters[Site].Delayed);
        for (ULONG Index = 0; Index < Delay; ++Index)
            YieldProcessor();
    }
}

static VOID
KiReportJitter(VOID)
{
    static PCSTR const Sites[] = {"InsertApc", "RemoveApc", "InsertDpc", "RemoveDpc", "EnterDispatcher",
                                  "WaitTimer", "WaitCommit", "WaitEnd", "TimerExpired"};
    static ULONG Previous[KiJitterCount];
    ULONG Seed = ReadULongAcquire(&KiJitterSeed);

    C_ASSERT(RTL_NUMBER_OF(Sites) == KiJitterCount);
    if (!Seed)
        return;

    for (ULONG Site = 0; Site < KiJitterCount; ++Site)
    {
        ULONG Delayed = (ULONG)ReadNoFence(&KiJitterCounters[Site].Delayed);
        if (Delayed == Previous[Site])
            continue;
        Previous[Site] = Delayed;
        DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL,
                   "[SMP] Jitter site=%s seed=%lu calls=%lu delayed=%lu\n",
                   Sites[Site], Seed, (ULONG)ReadNoFence(&KiJitterCounters[Site].Calls), Delayed);
    }
}

typedef struct _KI_SMP_SAMPLE
{
    volatile LONG State;
    ULONG Cpu;
    KIRQL Irql;
    PVOID Thread;
    PVOID Caller;
    PVOID Object;
    LONG Value;
} KI_SMP_SAMPLE;

typedef struct DECLSPEC_CACHEALIGN _KI_LOCK_STATE
{
    volatile LONG Depth[KiLockCount];
    PVOID volatile Objects[MAXIMUM_WAIT_OBJECTS];
} KI_LOCK_STATE;

static KI_LOCK_STATE KiHeldLocks[KE_MAXIMUM_PROCESSORS];
static KI_SMP_SAMPLE KiLockOrder[KiLockCount][KiLockCount];
static KI_SMP_SAMPLE KiUnbalanced[KiLockCount];
static KI_SMP_SAMPLE KiObjectOrder;
static KI_SMP_SAMPLE KiDpcDepth;
static KI_SMP_SAMPLE KiDpcTail;
static KI_SMP_SAMPLE KiDpcSingleton;

static
VOID
KiRecordSample(
    KI_SMP_SAMPLE *Sample,
    PVOID Caller,
    PVOID Object,
    LONG Value)
{
    if (ReadNoFence(&Sample->State) != 0 ||
        InterlockedCompareExchange(&Sample->State, 1, 0) != 0)
        return;

    Sample->Cpu = KeGetCurrentPrcb()->Number;
    Sample->Irql = KeGetCurrentIrql();
    Sample->Thread = KeGetCurrentThread();
    Sample->Caller = Caller;
    Sample->Object = Object;
    Sample->Value = Value;
    WriteRelease(&Sample->State, 2);
}

static
VOID
KiRecordAcquire(KI_LOCK_CLASS Class, PVOID Object, BOOLEAN TryOnly, PVOID Caller)
{
    ULONG Cpu = KeGetCurrentPrcb()->Number;
    ULONG Index;
    KI_LOCK_STATE *Held;

    ASSERT(Class < KiLockCount);
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    if (Cpu >= RTL_NUMBER_OF(KiHeldLocks))
        return;

    Held = &KiHeldLocks[Cpu];
    if (!TryOnly)
    {
        for (Index = 0; Index < KiLockCount; ++Index)
        {
            if (Index != (ULONG)Class && ReadNoFence(&Held->Depth[Index]) > 0)
                KiRecordSample(&KiLockOrder[Index][Class], Caller, Object, 0);
        }
    }
    if (Object)
    {
        ULONG Free = RTL_NUMBER_OF(Held->Objects);
        PVOID Previous;

        ASSERT(Class == KiLockObject);
        for (Index = 0; Index < RTL_NUMBER_OF(Held->Objects); ++Index)
        {
            PVOID Locked = ReadPointerAcquire(&Held->Objects[Index]);

            if (!Locked)
            {
                if (Free == RTL_NUMBER_OF(Held->Objects))
                    Free = Index;
            }
            else if (!TryOnly && (ULONG_PTR)Object < (ULONG_PTR)Locked)
            {
                KiRecordSample(&KiObjectOrder, Caller, Object, ReadNoFence(&Held->Depth[Class]));
            }
        }
        ASSERT(Free < RTL_NUMBER_OF(Held->Objects));
        if (Free == RTL_NUMBER_OF(Held->Objects))
            return;
        Previous = InterlockedExchangePointer(&Held->Objects[Free], Object);
        ASSERT(Previous == NULL);
        UNREFERENCED_PARAMETER(Previous);
    }
    InterlockedIncrement(&Held->Depth[Class]);
}

DECLSPEC_NOINLINE
VOID
KiTrackAcquire(KI_LOCK_CLASS Class, BOOLEAN TryOnly)
{
    ASSERT(Class != KiLockObject);
    KiRecordAcquire(Class, NULL, TryOnly, _ReturnAddress());
}

/* KiLockWaitObjects takes up to MAXIMUM_WAIT_OBJECTS in address order. KiUnlockWaitObjects releases in caller order. */
DECLSPEC_NOINLINE
VOID
KiTrackAcquireObject(PVOID Object, BOOLEAN TryOnly)
{
    ASSERT(Object != NULL);
    KiRecordAcquire(KiLockObject, Object, TryOnly, _ReturnAddress());
}

static
VOID
KiRecordRelease(KI_LOCK_CLASS Class, PVOID Object, PVOID Caller)
{
    ULONG Cpu = KeGetCurrentPrcb()->Number;
    volatile LONG *Depth;

    ASSERT(Class < KiLockCount);
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    if (Cpu >= RTL_NUMBER_OF(KiHeldLocks))
        return;

    Depth = &KiHeldLocks[Cpu].Depth[Class];
    if (Object)
    {
        KI_LOCK_STATE *Held = &KiHeldLocks[Cpu];
        ULONG Index;

        ASSERT(Class == KiLockObject);
        for (Index = 0; Index < RTL_NUMBER_OF(Held->Objects); ++Index)
        {
            if (ReadPointerAcquire(&Held->Objects[Index]) == Object)
            {
                PVOID Previous = InterlockedExchangePointer(&Held->Objects[Index], NULL);

                ASSERT(Previous == Object);
                UNREFERENCED_PARAMETER(Previous);
                break;
            }
        }
        if (Index == RTL_NUMBER_OF(Held->Objects))
        {
            KiRecordSample(&KiUnbalanced[Class], Caller, Object, 0);
            return;
        }
    }
    if (ReadNoFence(Depth) == 0)
        KiRecordSample(&KiUnbalanced[Class], Caller, Object, 0);
    else
        InterlockedDecrement(Depth);
}

DECLSPEC_NOINLINE
VOID
KiTrackRelease(KI_LOCK_CLASS Class)
{
    ASSERT(Class != KiLockObject);
    KiRecordRelease(Class, NULL, _ReturnAddress());
}

DECLSPEC_NOINLINE
VOID
KiTrackReleaseObject(PVOID Object)
{
    ASSERT(Object != NULL);
    KiRecordRelease(KiLockObject, Object, _ReturnAddress());
}

DECLSPEC_NOINLINE
VOID
KiCheckDpcQueue(PKDPC_DATA Queue)
{
    PSINGLE_LIST_ENTRY Head = &Queue->DpcList.ListHead;
    PSINGLE_LIST_ENTRY First = Head->Next;
    PSINGLE_LIST_ENTRY Tail = Queue->DpcList.LastEntry;
    LONG Depth = Queue->DpcQueueDepth;

    if (Depth < 0 || ((Depth == 0) != (First == NULL)))
        KiRecordSample(&KiDpcDepth, _ReturnAddress(), Queue, Depth);
    if (!Tail || ((Tail == Head) != (First == NULL)))
        KiRecordSample(&KiDpcTail, _ReturnAddress(), Queue, Depth);
    if (First && ((Depth == 1) != (First == Tail)))
        KiRecordSample(&KiDpcSingleton, _ReturnAddress(), Queue, Depth);
}

static
VOID
KiReportSample(KI_SMP_SAMPLE *Sample, PCSTR Kind, PCSTR From, PCSTR To)
{
    if (ReadAcquire(&Sample->State) != 2)
        return;

    WriteRelease(&Sample->State, 3);
    DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL,
               "[SMP] %s from=%s to=%s cpu=%lu thread=%p irql=%u caller=%p object=%p value=%ld\n",
               Kind, From, To, Sample->Cpu, Sample->Thread, Sample->Irql,
               Sample->Caller, Sample->Object, Sample->Value);
}

static
VOID
KiReportSmpChecks(VOID)
{
    static PCSTR const Names[] = {"APC", "Process", "Thread", "PRCB", "Timer", "Object"};
    ULONG Paths[KiLockCount] = {0};
    ULONG From, To, Via;

    C_ASSERT(RTL_NUMBER_OF(Names) == KiLockCount);
    C_ASSERT(KiLockCount <= 32);
    KiReportJitter();
    KiReportSample(&KiDpcDepth, "DpcDepth", "-", "-");
    KiReportSample(&KiDpcTail, "DpcTail", "-", "-");
    KiReportSample(&KiDpcSingleton, "DpcSingleton", "-", "-");
    KiReportSample(&KiObjectOrder, "ObjectAddressOrder", "Object", "Object");
    for (From = 0; From < KiLockCount; ++From)
    {
        KiReportSample(&KiUnbalanced[From], "UntrackedRelease", Names[From], "-");
        for (To = 0; To < KiLockCount; ++To)
            if (ReadAcquire(&KiLockOrder[From][To].State) >= 2)
                Paths[From] |= 1UL << To;
    }

    for (Via = 0; Via < KiLockCount; ++Via)
        for (From = 0; From < KiLockCount; ++From)
            if (Paths[From] & (1UL << Via))
                Paths[From] |= Paths[Via];

    for (From = 0; From < KiLockCount; ++From)
        for (To = 0; To < KiLockCount; ++To)
            if (Paths[To] & (1UL << From))
                KiReportSample(&KiLockOrder[From][To], "LockOrderCycle", Names[From], Names[To]);
}
