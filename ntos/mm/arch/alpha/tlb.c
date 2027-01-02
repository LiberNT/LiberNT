/* SPDX-License-Identifier: GPL-3.0-only */
#include "hardware.h"

VOID MiAlphaFlush(ULONG64 Address, ULONG64 Pages, BOOLEAN All, ULONG64 Processors)
{
    ULONG64 Current = MiAlphaPlatform.CurrentProcessorMask();
    if (!Current || (Current & (Current - 1)) || !(Current & MiAlphaActiveProcessors) ||
        (Processors & ~MiAlphaActiveProcessors)) MiAlphaPanic("invalid TLB processor mask");
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (Processors & Current) MiAlphaPlatform.LocalInvalidate(Address, Pages, All);
    Processors &= ~Current;
    if (Processors && (!MiAlphaPlatform.RemoteInvalidate ||
        !MiAlphaPlatform.RemoteInvalidate(Processors, Address, Pages, All)))
        MiAlphaPanic("unacknowledged TLB shootdown");
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
}
VOID MiArchTlbInvalidate(ULONG64 Address, ULONG64 Pages, BOOLEAN AllProcessors)
{
    if (!Pages) return;
    MiAlphaFlush(Address, Pages, FALSE, AllProcessors ? MiAlphaActiveProcessors : MiAlphaPlatform.CurrentProcessorMask());
}
VOID MiArchTlbInvalidateProcessors(ULONG64 Address, ULONG64 Pages, ULONG64 Processors)
{
    if (Pages && Processors) MiAlphaFlush(Address, Pages, FALSE, Processors);
}
VOID MiArchTlbInvalidateAll(BOOLEAN AllProcessors)
{
    MiAlphaFlush(0, 0, TRUE, AllProcessors ? MiAlphaActiveProcessors : MiAlphaPlatform.CurrentProcessorMask());
}
VOID MiArchInvalidateTlbSingle(PVOID Address, MI_TLB_SCOPE Scope)
{
    MiArchTlbInvalidate((ULONG_PTR)Address, 1, Scope == MiTlbAllProcessors);
}
VOID MiArchInvalidateTlbRange(PVOID Address, SIZE_T Size, MI_TLB_SCOPE Scope)
{
    ULONG64 Start = (ULONG_PTR)Address;
    if (!Size) return;
    if ((ULONG64)Size - 1 > ~(ULONG64)0 - Start)
        MiArchTlbInvalidateAll(Scope == MiTlbAllProcessors);
    else MiArchTlbInvalidate(Start & ~8191ULL, (((Start & 8191) + (ULONG64)Size - 1) >> 13) + 1,
                            Scope == MiTlbAllProcessors);
}
VOID MiArchInvalidateTlbAll(MI_TLB_SCOPE Scope) { MiArchTlbInvalidateAll(Scope == MiTlbAllProcessors); }
VOID MiArchSyncInstructionCache(PVOID Address, SIZE_T Length)
{
    UNREFERENCED_PARAMETER(Address);
    if (!Length) return;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    MiAlphaPlatform.LocalImb();
    /* Platform remote invalidation must perform IMB before acknowledging.
     * An initial conservative full shootdown also covers global mappings. */
    MiAlphaFlush(0, 0, TRUE, MiAlphaActiveProcessors);
}
