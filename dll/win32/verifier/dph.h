/*
 * PROJECT:     Application verifier
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Private header for the verifier engine debug page heap
 * COPYRIGHT:   Copyright 2025 LiberNT contributors
 */

#ifndef VERIFIER_DPH_H
#define VERIFIER_DPH_H

#define NTOS_MODE_USER
#include <ndk/ntndk.h>
#include <libernt/verifier.h>

/*
 * The engine heap handles start with a page laid out like a normal HEAP
 * so that ntdll finds Flags/ForceFlags at their usual offsets when it
 * arbitrates heap entry points through the verifier heap table.
 */
#include "../../../../../sdk/lib/rtl/heap.h"

#define NDEBUG
#include <debug.h>

/* RTL_HEAP_PARAMETERS is an ndk type but the commit routine typedef
   used inside heap.h is not always pulled in; make sure it is here. */

/*
 * ntdll does not export the Rtl*HeapLock helpers, so the engine implements
 * them on top of the exported critical section primitives. HEAP_LOCK is a
 * padded union whose first member is the critical section.
 */
#define RTL_HEAP_LOCK_SPIN_COUNT 4000

/* Alignment helpers private to the rtl, replicated for the engine */
#define ROUND_DOWN(n, align) \
    (((ULONG_PTR)(n)) & ~((ULONG_PTR)(align) - 1))

#define ROUND_UP(n, align) \
    ROUND_DOWN(((ULONG_PTR)(n)) + (align) - 1, (align))

FORCEINLINE
NTSTATUS
AVrfpInitializeHeapLock(IN OUT PHEAP_LOCK *Lock)
{
    return RtlInitializeCriticalSectionAndSpinCount(&(*Lock)->CriticalSection,
                                                    RTL_HEAP_LOCK_SPIN_COUNT);
}

/* ntdll does not export its executable memory helpers either. They are thin
   wrappers over the exported Nt entries, which report the range to the x64
   emulator where the Zw entries would bypass it. */
FORCEINLINE
NTSTATUS
RtlpAllocateExecutableMemory(IN OUT PVOID *BaseAddress,
                             IN OUT PSIZE_T Size,
                             IN ULONG AllocationType)
{
    return NtAllocateVirtualMemory(NtCurrentProcess(), BaseAddress, 0, Size,
                                   AllocationType, PAGE_EXECUTE_READWRITE);
}

FORCEINLINE
NTSTATUS
RtlpFreeExecutableMemory(IN OUT PVOID *BaseAddress,
                         IN OUT PSIZE_T Size,
                         IN ULONG FreeType)
{
    return NtFreeVirtualMemory(NtCurrentProcess(), BaseAddress, Size, FreeType);
}

FORCEINLINE
NTSTATUS
RtlpProtectExecutableMemory(IN OUT PVOID *BaseAddress,
                            IN OUT PSIZE_T Size,
                            IN ULONG NewProtection,
                            OUT PULONG OldProtection)
{
    return NtProtectVirtualMemory(NtCurrentProcess(), BaseAddress, Size,
                                  NewProtection, OldProtection);
}

FORCEINLINE
NTSTATUS
AVrfpDeleteHeapLock(IN OUT PHEAP_LOCK Lock)
{
    return RtlDeleteCriticalSection(&Lock->CriticalSection);
}

FORCEINLINE
NTSTATUS
AVrfpEnterHeapLock(IN OUT PHEAP_LOCK Lock, IN BOOLEAN Exclusive)
{
    UNREFERENCED_PARAMETER(Exclusive);
    return RtlEnterCriticalSection(&Lock->CriticalSection);
}

FORCEINLINE
BOOLEAN
AVrfpTryEnterHeapLock(IN OUT PHEAP_LOCK Lock, IN BOOLEAN Exclusive)
{
    UNREFERENCED_PARAMETER(Exclusive);
    return RtlTryEnterCriticalSection(&Lock->CriticalSection);
}

FORCEINLINE
NTSTATUS
AVrfpLeaveHeapLock(IN OUT PHEAP_LOCK Lock)
{
    return RtlLeaveCriticalSection(&Lock->CriticalSection);
}

#define RtlInitializeHeapLock AVrfpInitializeHeapLock
#define RtlDeleteHeapLock     AVrfpDeleteHeapLock
#define RtlEnterHeapLock      AVrfpEnterHeapLock
#define RtlTryEnterHeapLock   AVrfpTryEnterHeapLock
#define RtlLeaveHeapLock      AVrfpLeaveHeapLock

/* Engine-internal shared state implemented in engine.c */
extern RTL_VERIFIER_NTDLLHEAPFREE_CALLBACK AVrfpHelperHeapFreeNotification;

FORCEINLINE
VOID
NTAPI
AVrfInternalHeapFreeNotification(PVOID AllocationBase, SIZE_T AllocationSize)
{
    if (AVrfpHelperHeapFreeNotification)
        AVrfpHelperHeapFreeNotification(AllocationBase, AllocationSize);
}

/* Engine arbitration implemented in engine.c */
BOOLEAN NTAPI AVrfpShouldUsePageHeap(VOID);
BOOLEAN NTAPI AVrfpVerifierHeapEnabledForProcess(VOID);

/* Engine heap table entry points implemented in dph.c */
HANDLE NTAPI AVrfDebugPageHeapCreate(ULONG Flags, PVOID Addr, SIZE_T TotalSize, SIZE_T CommitSize, PVOID Lock, PRTL_HEAP_PARAMETERS Parameters);
PVOID NTAPI AVrfDebugPageHeapDestroy(HANDLE HeapPtr);
PVOID NTAPI AVrfDebugPageHeapAllocate(IN PVOID HeapPtr, IN ULONG Flags, IN SIZE_T Size);
BOOLEAN NTAPI AVrfDebugPageHeapFree(HANDLE HeapPtr, ULONG Flags, PVOID Ptr);
PVOID NTAPI AVrfDebugPageHeapReAllocate(HANDLE HeapPtr, ULONG Flags, PVOID Ptr, SIZE_T Size);
SIZE_T NTAPI AVrfDebugPageHeapSizeOfHeap(HANDLE HeapHandle, ULONG Flags, PVOID Ptr);
BOOLEAN NTAPI AVrfDebugPageHeapValidate(PVOID HeapHandle, ULONG Flags, PVOID BaseAddress);
BOOLEAN NTAPI AVrfDebugPageHeapGetUserInfo(PVOID HeapHandle, ULONG Flags, PVOID BaseAddress, PVOID *UserValue, PULONG UserFlags);
BOOLEAN NTAPI AVrfDebugPageHeapSetUserValue(PVOID HeapHandle, ULONG Flags, PVOID BaseAddress, PVOID UserValue);
BOOLEAN NTAPI AVrfDebugPageHeapSetUserFlags(PVOID HeapHandle, ULONG Flags, PVOID BaseAddress, ULONG UserFlagsMask, ULONG UserFlagsBits);
BOOLEAN NTAPI AVrfDebugPageHeapLock(HANDLE HeapPtr);
BOOLEAN NTAPI AVrfDebugPageHeapUnlock(HANDLE HeapPtr);

#endif /* VERIFIER_DPH_H */
