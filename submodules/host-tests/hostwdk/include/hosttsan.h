/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tells the thread sanitizer the order of the volatile accesses and fences of the headers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* A source is included after this header. Without the sanitizer it uses the definitions of the headers. */
#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define HOST_THREAD_SANITIZER
#endif
#endif
#if defined(__SANITIZE_THREAD__) && !defined(HOST_THREAD_SANITIZER)
#define HOST_THREAD_SANITIZER
#endif

#ifdef HOST_THREAD_SANITIZER
#undef ReadNoFence
#undef ReadAcquire
#undef WriteNoFence
#undef WriteRelease
#undef ReadPointerNoFence
#undef ReadPointerAcquire
#undef WritePointerNoFence
#undef WritePointerRelease
#undef ReadULongPtrNoFence
#undef WriteULongPtrNoFence
#undef MemoryBarrier
#undef KeMemoryBarrier
#define ReadNoFence(Source) __atomic_load_n((LONG const volatile *)(Source), __ATOMIC_RELAXED)
#define ReadAcquire(Source) __atomic_load_n((LONG const volatile *)(Source), __ATOMIC_ACQUIRE)
#define WriteNoFence(Target, Value) __atomic_store_n((LONG volatile *)(Target), Value, __ATOMIC_RELAXED)
#define WriteRelease(Target, Value) __atomic_store_n((LONG volatile *)(Target), Value, __ATOMIC_RELEASE)
#define ReadPointerNoFence(Source) __atomic_load_n((PVOID const volatile *)(Source), __ATOMIC_RELAXED)
#define ReadPointerAcquire(Source) __atomic_load_n((PVOID const volatile *)(Source), __ATOMIC_ACQUIRE)
#define WritePointerNoFence(Target, Value) __atomic_store_n((PVOID volatile *)(Target), Value, __ATOMIC_RELAXED)
#define WritePointerRelease(Target, Value) __atomic_store_n((PVOID volatile *)(Target), Value, __ATOMIC_RELEASE)
#define ReadULongPtrNoFence(Source) __atomic_load_n((ULONG_PTR const volatile *)(Source), __ATOMIC_RELAXED)
#define WriteULongPtrNoFence(Target, Value) __atomic_store_n((ULONG_PTR volatile *)(Target), Value, __ATOMIC_RELAXED)

/* It knows no fence: an exchange on one shared variable orders the same accesses */
static __inline VOID HostSanitizerFence(VOID)
{
    static LONG Fence;

    __atomic_exchange_n(&Fence, 1, __ATOMIC_SEQ_CST);
}
#define MemoryBarrier() HostSanitizerFence()
#define KeMemoryBarrier() HostSanitizerFence()
#endif
