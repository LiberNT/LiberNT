/*
 * PROJECT:     LiberNT host-native network tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test types for socket send window ownership
 * COPYRIGHT:   Copyright 2026 Igor Zateryukin <xor2003@users.noreply.github.com>
 */
#pragma once

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef void VOID;
typedef char *PCHAR;
typedef uint32_t ULONG;
typedef int32_t LONG;
typedef unsigned char BOOLEAN;
typedef void *PVOID;
typedef size_t SIZE_T;
#define PAGE_SIZE 4096
#define ROUND_TO_PAGES(N) (((N) + PAGE_SIZE - 1) & ~(size_t)(PAGE_SIZE - 1))
#define SYSTEM_CACHE_ALIGNMENT_SIZE 128
#define ReadAcquire(P) __atomic_load_n(P, __ATOMIC_ACQUIRE)
#define InterlockedAdd(P, V) __atomic_add_fetch(P, V, __ATOMIC_SEQ_CST)
static inline LONG InterlockedCompareExchange(volatile LONG *P, LONG Value, LONG Expected)
{
    __atomic_compare_exchange_n(P, &Expected, Value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return Expected;
}
typedef int32_t NTSTATUS;
typedef struct {
    ULONG Flags;
    struct { PCHAR Window; ULONG Size, BytesUsed; } Send;
    struct { void *InFlightRequest; } SendIrp;
    PCHAR PendingSendWindow;
    ULONG PendingSendWindowSize;
} AFD_FCB, *PAFD_FCB;
#define STATUS_SUCCESS 0
#define STATUS_NO_MEMORY (-1)
/* sdk/include/libernt/drivers/afd/shared.h */
#define AFD_ENDPOINT_CONNECTIONLESS 0x1
#define ASSERT assert
#define RtlCopyMemory memcpy
#define PagedPool 1
#define NonPagedPoolNx 2
#define ExAllocatePoolWithTag(Pool, Size, Tag) Allocate(Pool, Size)
#define ExFreePoolWithTag(Pointer, Tag) Release(Pointer)

void *Allocate(int Pool, size_t Size);
void Release(void *Pointer);
PCHAR AfdAllocateWindow(ULONG Size);
BOOLEAN AfdWindowResident(PCHAR Window);
VOID AfdFreeWindow(PCHAR Window);
NTSTATUS AfdSetSendWindowSize(PAFD_FCB Fcb, ULONG Size);
VOID AfdApplySendWindow(PAFD_FCB Fcb);
