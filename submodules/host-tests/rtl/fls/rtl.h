/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host environment for compiling sdk/lib/rtl/fls.c
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef int32_t LONG, NTSTATUS;
typedef uint32_t ULONG, *PULONG;
typedef uintptr_t ULONG_PTR;
typedef unsigned char BOOLEAN;
typedef void VOID, *PVOID, *HANDLE;

#define TRUE 1
#define FALSE 0
#define NTAPI
#define WINAPI
#define DECLSPEC_HOTPATCH
#define _In_
#define _In_opt_
#define _Out_
#define _Inout_
#define ANYSIZE_ARRAY 1
#define HEAP_ZERO_MEMORY 8

#define STATUS_SUCCESS ((NTSTATUS)0x00000000)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)

#define FIELD_OFFSET(Type, Field) offsetof(Type, Field)
#define CONTAINING_RECORD(Address, Type, Field) ((Type *)((char *)(Address) - offsetof(Type, Field)))
#define RTL_NUMBER_OF(Array) (sizeof(Array) / sizeof((Array)[0]))
#define ASSERT(Condition) do { if (!(Condition)) { fprintf(stderr, "ASSERT %s:%d %s\n", __FILE__, __LINE__, #Condition); abort(); } } while (0)

typedef struct _HOST_FRAME
{
    jmp_buf Context;
    struct _HOST_FRAME *Previous;
} HOST_FRAME;

extern __thread HOST_FRAME *HostFrame;

#define _SEH2_TRY { HOST_FRAME Frame; volatile BOOLEAN Abnormal = TRUE; Frame.Previous = HostFrame; HostFrame = &Frame; if (!setjmp(Frame.Context)) {
#define _SEH2_FINALLY Abnormal = FALSE; } HostFrame = Frame.Previous; {
#define _SEH2_END } if (Abnormal) longjmp(HostFrame->Context, 1); }
#define _SEH2_AbnormalTermination() Abnormal

typedef struct _LIST_ENTRY
{
    struct _LIST_ENTRY *Flink;
    struct _LIST_ENTRY *Blink;
} LIST_ENTRY, *PLIST_ENTRY;

typedef struct _RTL_CRITICAL_SECTION
{
    struct _RTL_CRITICAL_SECTION_DEBUG *DebugInfo;
    LONG LockCount;
    LONG RecursionCount;
    HANDLE OwningThread;
    HANDLE LockSemaphore;
    ULONG_PTR SpinCount;
} RTL_CRITICAL_SECTION, *PRTL_CRITICAL_SECTION;

typedef struct _RTL_CRITICAL_SECTION_DEBUG
{
    uint16_t Type;
    uint16_t CreatorBackTraceIndex;
    PRTL_CRITICAL_SECTION CriticalSection;
    LIST_ENTRY ProcessLocksList;
    ULONG EntryCount;
    ULONG ContentionCount;
    ULONG Spare[2];
} RTL_CRITICAL_SECTION_DEBUG;

typedef struct _RTL_CONDITION_VARIABLE
{
    ULONG_PTR Wakes;
} RTL_CONDITION_VARIABLE, *PRTL_CONDITION_VARIABLE;

#define RTL_CONDITION_VARIABLE_INIT { 0 }

typedef VOID (NTAPI *PFLS_CALLBACK_FUNCTION)(PVOID Data);

typedef struct _FLS_CALLBACK
{
    PVOID Unknown;
    PFLS_CALLBACK_FUNCTION Callback;
} FLS_CALLBACK, *PFLS_CALLBACK;

typedef struct _FLS_INFO_CHUNK
{
    ULONG Count;
    FLS_CALLBACK Callbacks[ANYSIZE_ARRAY];
} FLS_INFO_CHUNK, *PFLS_INFO_CHUNK;

typedef struct _GLOBAL_FLS_DATA
{
    PFLS_INFO_CHUNK FlsCallbackChunks[8];
    LIST_ENTRY FlsListHead;
    ULONG FlsHighIndex;
} GLOBAL_FLS_DATA, *PGLOBAL_FLS_DATA;

typedef struct _TEB_FLS_DATA
{
    LIST_ENTRY FlsListEntry;
    PVOID *FlsDataChunks[8];
} TEB_FLS_DATA, *PTEB_FLS_DATA;

typedef struct _TEB
{
    struct
    {
        HANDLE UniqueProcess;
        HANDLE UniqueThread;
    } ClientId;
    PTEB_FLS_DATA FlsData;
} TEB, *PTEB;

PTEB NtCurrentTeb(VOID);
BOOLEAN RtlpWaitCouldDeadlock(VOID);
NTSTATUS RtlEnterCriticalSection(PRTL_CRITICAL_SECTION Lock);
NTSTATUS RtlLeaveCriticalSection(PRTL_CRITICAL_SECTION Lock);
NTSTATUS RtlSleepConditionVariableCS(PRTL_CONDITION_VARIABLE Variable, PRTL_CRITICAL_SECTION Lock, PVOID TimeOut);
VOID RtlWakeAllConditionVariable(PRTL_CONDITION_VARIABLE Variable);

#define RtlGetProcessHeap() NULL
#define RtlAllocateHeap(Heap, Flags, Size) calloc(1, Size)
#define RtlFreeHeap(Heap, Flags, Pointer) free(Pointer)

static inline PVOID InterlockedExchangePointer(PVOID volatile *Target, PVOID Value)
{
    return __atomic_exchange_n(Target, Value, __ATOMIC_SEQ_CST);
}

static inline PVOID InterlockedCompareExchangePointer(PVOID volatile *Target, PVOID New, PVOID Old)
{
    __atomic_compare_exchange_n(Target, &Old, New, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return Old;
}

static inline VOID InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    Entry->Flink = Head;
    Entry->Blink = Head->Blink;
    Head->Blink->Flink = Entry;
    Head->Blink = Entry;
}

static inline VOID RemoveEntryList(PLIST_ENTRY Entry)
{
    Entry->Blink->Flink = Entry->Flink;
    Entry->Flink->Blink = Entry->Blink;
}
