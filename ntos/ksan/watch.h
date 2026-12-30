#pragma once

#include "ksan.h"

typedef struct
{
    KSAN_ADDRESS Address;
    KSAN_SIZE Size;
    KSAN_ADDRESS Caller;
    KSAN_ADDRESS Cpu;
    unsigned Write;
} KCSAN_ACCESS;

typedef struct
{
    unsigned long long Sequence;
    KCSAN_ACCESS Access;
} KCSAN_WATCH;

static inline unsigned long long
KcsanArm(KCSAN_WATCH *Watch, unsigned long long Sequence, const KCSAN_ACCESS *Access)
{
    if ((Sequence & 3) || !__atomic_compare_exchange_n(&Watch->Sequence, &Sequence, Sequence + 1,
                                                        0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
        return 0;
    __atomic_store_n(&Watch->Access.Address, Access->Address, __ATOMIC_RELAXED);
    __atomic_store_n(&Watch->Access.Size, Access->Size, __ATOMIC_RELAXED);
    __atomic_store_n(&Watch->Access.Caller, Access->Caller, __ATOMIC_RELAXED);
    __atomic_store_n(&Watch->Access.Cpu, Access->Cpu, __ATOMIC_RELAXED);
    __atomic_store_n(&Watch->Access.Write, Access->Write, __ATOMIC_RELAXED);
    __atomic_store_n(&Watch->Sequence, Sequence + 2, __ATOMIC_RELEASE);
    return Sequence + 2;
}

static inline int
KcsanMatch(KCSAN_WATCH *Watch, unsigned long long Sequence, const KCSAN_ACCESS *Current, KCSAN_ACCESS *Other)
{
    if ((Sequence & 3) != 2)
        return 0;
    Other->Address = __atomic_load_n(&Watch->Access.Address, __ATOMIC_RELAXED);
    Other->Size = __atomic_load_n(&Watch->Access.Size, __ATOMIC_RELAXED);
    if (!Current->Size || !Other->Size ||
        (Current->Address >= Other->Address ? Current->Address - Other->Address >= Other->Size
                                            : Other->Address - Current->Address >= Current->Size))
        return 0;
    Other->Write = __atomic_load_n(&Watch->Access.Write, __ATOMIC_RELAXED);
    Other->Cpu = __atomic_load_n(&Watch->Access.Cpu, __ATOMIC_RELAXED);
    if (!(Other->Write || Current->Write) || Other->Cpu == Current->Cpu)
        return 0;
    Other->Caller = __atomic_load_n(&Watch->Access.Caller, __ATOMIC_RELAXED);
    return __atomic_compare_exchange_n(&Watch->Sequence, &Sequence, Sequence + 1, 0,
                                       __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
}

typedef struct
{
    unsigned State;
    unsigned long long MatchSequence;
    KSAN_ADDRESS MatchAddress;
    KCSAN_ACCESS Current;
    KCSAN_ACCESS Other;
} KCSAN_REPORT;

typedef struct
{
    KCSAN_REPORT Reports[16];
    unsigned Next;
    unsigned Dropped;
} KCSAN_QUEUE;

static inline void
KcsanPublish(KCSAN_QUEUE *Queue, unsigned long long Sequence,
             const KCSAN_ACCESS *Current, const KCSAN_ACCESS *Other)
{
    unsigned Start = __atomic_fetch_add(&Queue->Next, 1, __ATOMIC_RELAXED);
    unsigned Count = sizeof(Queue->Reports) / sizeof(Queue->Reports[0]);
    KSAN_ADDRESS Address = Current->Address > Other->Address ? Current->Address : Other->Address;

    for (unsigned Index = 0; Index < Count; ++Index)
    {
        KCSAN_REPORT *Report = &Queue->Reports[(Start + Index) % Count];
        unsigned Free = 0;

        if (__atomic_load_n(&Report->State, __ATOMIC_RELAXED) != 0 ||
            !__atomic_compare_exchange_n(&Report->State, &Free, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            continue;

        __atomic_store_n(&Report->MatchSequence, Sequence | 1, __ATOMIC_SEQ_CST);
        __atomic_store_n(&Report->MatchAddress, Address, __ATOMIC_SEQ_CST);
        __atomic_store_n(&Report->MatchSequence, Sequence, __ATOMIC_SEQ_CST);
        Report->Current = *Current;
        Report->Other = *Other;
        __atomic_store_n(&Report->State, 2, __ATOMIC_RELEASE);
        return;
    }
    __atomic_fetch_add(&Queue->Dropped, 1, __ATOMIC_RELAXED);
}
