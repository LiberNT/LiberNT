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
