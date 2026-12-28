/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Fiber local storage
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *              Based on Wine dlls/ntdll/thread.c, Copyright 1996, 2003 Alexandre Julliard
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define RTLP_FLS_MAXIMUM_INDEX 0xFF0
#define RTLP_FLS_NO_CALLBACK ((PFLS_CALLBACK_FUNCTION)~(ULONG_PTR)0)
#define RTLP_FLS_FREEING_THREAD(Slot) ((Slot)->Unknown)

typedef VOID (NTAPI *PRTLP_FLS_CALLBACK_DISPATCHER)(PFLS_CALLBACK_FUNCTION Callback, PVOID Data);

static PRTLP_FLS_CALLBACK_DISPATCHER volatile RtlpFlsCallbackDispatcher;

static GLOBAL_FLS_DATA RtlpFlsData =
{
    { NULL },
    { &RtlpFlsData.FlsListHead, &RtlpFlsData.FlsListHead }
};

static RTL_CRITICAL_SECTION RtlpFlsLock;
static RTL_CRITICAL_SECTION_DEBUG RtlpFlsLockDebug =
{
    0, 0, &RtlpFlsLock,
    { &RtlpFlsLockDebug.ProcessLocksList, &RtlpFlsLockDebug.ProcessLocksList },
    0, 0, { 0 }
};
static RTL_CRITICAL_SECTION RtlpFlsLock = { &RtlpFlsLockDebug, -1, 0, 0, 0, 0 };

typedef struct _RTLP_FLS_CALL
{
    LIST_ENTRY ListEntry;
    PFLS_CALLBACK Slot;
    PFLS_CALLBACK WaitingFor;
    HANDLE Thread;
    PTEB_FLS_DATA ExitingData;
    BOOLEAN NeedsCaller;
    BOOLEAN Awaited;
    BOOLEAN OnHeap;
} RTLP_FLS_CALL, *PRTLP_FLS_CALL;

static LIST_ENTRY RtlpFlsCalls = { &RtlpFlsCalls, &RtlpFlsCalls };
static RTL_CONDITION_VARIABLE RtlpFlsCallDone = RTL_CONDITION_VARIABLE_INIT;
static ULONG RtlpFlsWaiters;

VOID
NTAPI
RtlpSetFlsCallbackDispatcher(
    _In_opt_ PRTLP_FLS_CALLBACK_DISPATCHER Dispatcher)
{
    InterlockedExchangePointer((PVOID volatile *)&RtlpFlsCallbackDispatcher, (PVOID)Dispatcher);
}

VOID
NTAPI
RtlpCallFlsCallback(
    _In_ PFLS_CALLBACK_FUNCTION Callback,
    _In_opt_ PVOID Data)
{
    PRTLP_FLS_CALLBACK_DISPATCHER Dispatcher;

    Dispatcher = (PRTLP_FLS_CALLBACK_DISPATCHER)InterlockedCompareExchangePointer((PVOID volatile *)&RtlpFlsCallbackDispatcher, NULL, NULL);
    if (Dispatcher)
        Dispatcher(Callback, Data);
    else
        Callback(Data);
}

static
ULONG
RtlpFlsChunkSize(
    _In_ ULONG ChunkIndex)
{
    return 0x10 << ChunkIndex;
}

static
ULONG
RtlpFlsIndexFromChunkIndex(
    _In_ ULONG ChunkIndex,
    _In_ ULONG Index)
{
    return 0x10 * ((1 << ChunkIndex) - 1) + Index;
}

static
ULONG
RtlpFlsChunkIndexFromIndex(
    _In_ ULONG Index,
    _Out_ PULONG IndexInChunk)
{
    ULONG ChunkIndex = 0;

    while (Index >= RtlpFlsChunkSize(ChunkIndex))
        Index -= RtlpFlsChunkSize(ChunkIndex++);

    *IndexInChunk = Index;
    return ChunkIndex;
}

PTEB_FLS_DATA
NTAPI
RtlpAllocateFlsData(VOID)
{
    PTEB_FLS_DATA FlsData;

    FlsData = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*FlsData));
    if (!FlsData)
        return NULL;

    RtlEnterCriticalSection(&RtlpFlsLock);
    InsertTailList(&RtlpFlsData.FlsListHead, &FlsData->FlsListEntry);
    RtlLeaveCriticalSection(&RtlpFlsLock);

    return FlsData;
}

NTSTATUS
WINAPI
DECLSPEC_HOTPATCH
RtlFlsAlloc(
    _In_opt_ PFLS_CALLBACK_FUNCTION Callback,
    _Out_ PULONG Index)
{
    PFLS_INFO_CHUNK Chunk;
    ULONG ChunkIndex, IndexInChunk;
    PTEB Teb = NtCurrentTeb();

    if (!Teb->FlsData && !(Teb->FlsData = RtlpAllocateFlsData()))
        return STATUS_NO_MEMORY;

    RtlEnterCriticalSection(&RtlpFlsLock);

    for (ChunkIndex = 0; ChunkIndex < RTL_NUMBER_OF(RtlpFlsData.FlsCallbackChunks); ChunkIndex++)
    {
        Chunk = RtlpFlsData.FlsCallbackChunks[ChunkIndex];
        if (!Chunk || Chunk->Count < RtlpFlsChunkSize(ChunkIndex))
            break;
    }

    if (ChunkIndex == RTL_NUMBER_OF(RtlpFlsData.FlsCallbackChunks))
    {
        RtlLeaveCriticalSection(&RtlpFlsLock);
        return STATUS_NO_MEMORY;
    }

    Chunk = RtlpFlsData.FlsCallbackChunks[ChunkIndex];
    if (Chunk)
    {
        for (IndexInChunk = 0; IndexInChunk < RtlpFlsChunkSize(ChunkIndex); IndexInChunk++)
        {
            if (!Chunk->Callbacks[IndexInChunk].Callback)
                break;
        }

        ASSERT(IndexInChunk < RtlpFlsChunkSize(ChunkIndex));
    }
    else
    {
        Chunk = RtlAllocateHeap(RtlGetProcessHeap(),
                                HEAP_ZERO_MEMORY,
                                FIELD_OFFSET(FLS_INFO_CHUNK, Callbacks) +
                                sizeof(Chunk->Callbacks[0]) * RtlpFlsChunkSize(ChunkIndex));
        if (!Chunk)
        {
            RtlLeaveCriticalSection(&RtlpFlsLock);
            return STATUS_NO_MEMORY;
        }

        RtlpFlsData.FlsCallbackChunks[ChunkIndex] = Chunk;
        if (ChunkIndex)
        {
            IndexInChunk = 0;
        }
        else
        {
            Chunk->Count = 1;
            Chunk->Callbacks[0].Callback = RTLP_FLS_NO_CALLBACK;
            IndexInChunk = 1;
        }
    }

    Chunk->Count++;
    Chunk->Callbacks[IndexInChunk].Callback = Callback ? Callback : RTLP_FLS_NO_CALLBACK;

    *Index = RtlpFlsIndexFromChunkIndex(ChunkIndex, IndexInChunk);
    if (*Index > RtlpFlsData.FlsHighIndex)
        RtlpFlsData.FlsHighIndex = *Index;

    RtlLeaveCriticalSection(&RtlpFlsLock);
    return STATUS_SUCCESS;
}

static
PRTLP_FLS_CALL
RtlpFindFlsCall(
    _In_ PFLS_CALLBACK Slot,
    _In_opt_ HANDLE Thread,
    _In_opt_ PTEB_FLS_DATA ExitingData)
{
    PRTLP_FLS_CALL Call;
    PLIST_ENTRY Entry;

    for (Entry = RtlpFlsCalls.Flink; Entry != &RtlpFlsCalls; Entry = Entry->Flink)
    {
        Call = CONTAINING_RECORD(Entry, RTLP_FLS_CALL, ListEntry);
        if (Call->Slot == Slot &&
            (!Thread || Call->Thread == Thread) &&
            (!ExitingData || Call->ExitingData == ExitingData))
        {
            return Call;
        }
    }

    return NULL;
}

static
BOOLEAN
RtlpFlsWaitNeedsCaller(
    _In_ PFLS_CALLBACK Slot,
    _In_ HANDLE Caller)
{
    HANDLE FreeingThread = RTLP_FLS_FREEING_THREAD(Slot);
    PRTLP_FLS_CALL Call;
    PLIST_ENTRY Entry;

    if (FreeingThread == Caller)
        return TRUE;

    for (Entry = RtlpFlsCalls.Flink; Entry != &RtlpFlsCalls; Entry = Entry->Flink)
    {
        Call = CONTAINING_RECORD(Entry, RTLP_FLS_CALL, ListEntry);
        if (Call->Slot == Slot && Call->NeedsCaller &&
            (!FreeingThread || Call->Awaited || Call->Thread == FreeingThread))
        {
            return TRUE;
        }
    }

    return FALSE;
}

static
VOID
RtlpMarkFlsCalls(
    _In_ HANDLE Caller)
{
    PRTLP_FLS_CALL Call;
    PLIST_ENTRY Entry;
    BOOLEAN Changed;

    for (Entry = RtlpFlsCalls.Flink; Entry != &RtlpFlsCalls; Entry = Entry->Flink)
    {
        Call = CONTAINING_RECORD(Entry, RTLP_FLS_CALL, ListEntry);
        Call->NeedsCaller = Call->Thread == Caller;
    }

    do
    {
        Changed = FALSE;
        for (Entry = RtlpFlsCalls.Flink; Entry != &RtlpFlsCalls; Entry = Entry->Flink)
        {
            Call = CONTAINING_RECORD(Entry, RTLP_FLS_CALL, ListEntry);
            if (!Call->NeedsCaller && Call->WaitingFor && RtlpFlsWaitNeedsCaller(Call->WaitingFor, Caller))
            {
                Call->NeedsCaller = TRUE;
                Changed = TRUE;
            }
        }
    } while (Changed);
}

static
BOOLEAN
RtlpAwaitFlsCalls(
    _In_ PFLS_CALLBACK Slot,
    _In_ BOOLEAN Await)
{
    PRTLP_FLS_CALL Call;
    PLIST_ENTRY Entry;
    BOOLEAN Found = FALSE;

    for (Entry = RtlpFlsCalls.Flink; Entry != &RtlpFlsCalls; Entry = Entry->Flink)
    {
        Call = CONTAINING_RECORD(Entry, RTLP_FLS_CALL, ListEntry);
        if (Call->Slot != Slot)
            continue;

        Call->Awaited = Await && !Call->NeedsCaller;
        if (Call->Awaited)
            Found = TRUE;
    }

    return Found;
}

static
VOID
RtlpSetFlsWait(
    _In_ HANDLE Thread,
    _In_opt_ PFLS_CALLBACK Slot)
{
    PRTLP_FLS_CALL Call;
    PLIST_ENTRY Entry;

    for (Entry = RtlpFlsCalls.Flink; Entry != &RtlpFlsCalls; Entry = Entry->Flink)
    {
        Call = CONTAINING_RECORD(Entry, RTLP_FLS_CALL, ListEntry);
        if (Call->Thread == Thread)
            Call->WaitingFor = Slot;
    }
}

static
VOID
RtlpWaitForFlsCall(
    _In_ PFLS_CALLBACK Slot,
    _In_ HANDLE Thread)
{
    RtlpSetFlsWait(Thread, Slot);
    RtlpFlsWaiters++;
    RtlSleepConditionVariableCS(&RtlpFlsCallDone, &RtlpFlsLock, NULL);
    RtlpFlsWaiters--;
    RtlpSetFlsWait(Thread, NULL);
}

static
VOID
RtlpWakeFlsWaiters(VOID)
{
    if (RtlpFlsWaiters)
        RtlWakeAllConditionVariable(&RtlpFlsCallDone);
}

/* A callback that ended its thread never returns */
static
VOID
RtlpAbandonFlsCalls(
    _In_ HANDLE Thread)
{
    PLIST_ENTRY Entry, NextEntry;
    PRTLP_FLS_CALL Call;

    RtlEnterCriticalSection(&RtlpFlsLock);
    for (Entry = RtlpFlsCalls.Flink; Entry != &RtlpFlsCalls; Entry = NextEntry)
    {
        NextEntry = Entry->Flink;
        Call = CONTAINING_RECORD(Entry, RTLP_FLS_CALL, ListEntry);
        if (Call->Thread != Thread)
            continue;

        if (Call->Slot && RTLP_FLS_FREEING_THREAD(Call->Slot) == Thread)
            RTLP_FLS_FREEING_THREAD(Call->Slot) = NULL;
        RemoveEntryList(Entry);
        if (Call->OnHeap)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Call);
    }
    RtlpWakeFlsWaiters();
    RtlLeaveCriticalSection(&RtlpFlsLock);
}

static
BOOLEAN
RtlpRunFlsCallback(
    _In_ PFLS_CALLBACK Slot,
    _Inout_ PVOID *Value,
    _In_opt_ PTEB_FLS_DATA ExitingData,
    _In_opt_ HANDLE PreviousThread)
{
    PFLS_CALLBACK_FUNCTION Callback = Slot->Callback;
    PVOID Data = *Value;
    RTLP_FLS_CALL StackCall;
    PRTLP_FLS_CALL Call;
    BOOLEAN Allocated;

    if (!ExitingData || !Callback || Callback == RTLP_FLS_NO_CALLBACK)
        *Value = NULL;
    if (!Callback || Callback == RTLP_FLS_NO_CALLBACK)
        return TRUE;

    Call = RtlpWaitCouldDeadlock() ? NULL : RtlAllocateHeap(RtlGetProcessHeap(), 0, sizeof(*Call));
    if (Call)
    {
        Call->OnHeap = TRUE;
    }
    else
    {
        Call = &StackCall;
        Call->OnHeap = FALSE;
    }
    Call->Slot = Slot;
    Call->WaitingFor = NULL;
    Call->NeedsCaller = FALSE;
    Call->Awaited = FALSE;
    Call->Thread = NtCurrentTeb()->ClientId.UniqueThread;
    Call->ExitingData = ExitingData;
    InsertTailList(&RtlpFlsCalls, &Call->ListEntry);
    RtlLeaveCriticalSection(&RtlpFlsLock);

    _SEH2_TRY
    {
        RtlpCallFlsCallback(Callback, Data);
    }
    _SEH2_FINALLY
    {
        RtlEnterCriticalSection(&RtlpFlsLock);
        RemoveEntryList(&Call->ListEntry);
        Allocated = Call->Slot != NULL;
        if (Allocated && ExitingData)
            *Value = NULL;
        if (Call->OnHeap)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Call);

        if (_SEH2_AbnormalTermination())
        {
            if (Allocated && !ExitingData)
                RTLP_FLS_FREEING_THREAD(Slot) = PreviousThread;
            RtlpWakeFlsWaiters();
            RtlLeaveCriticalSection(&RtlpFlsLock);
        }
        else
        {
            RtlpWakeFlsWaiters();
        }
    }
    _SEH2_END;

    return Allocated;
}

static
PVOID *
RtlpFindFlsValue(
    _In_ PFLS_CALLBACK Slot,
    _In_ ULONG ChunkIndex,
    _In_ ULONG IndexInChunk)
{
    PTEB_FLS_DATA FlsData;
    PLIST_ENTRY Entry;

    for (Entry = RtlpFlsData.FlsListHead.Flink; Entry != &RtlpFlsData.FlsListHead; Entry = Entry->Flink)
    {
        FlsData = CONTAINING_RECORD(Entry, TEB_FLS_DATA, FlsListEntry);
        if (FlsData->FlsDataChunks[ChunkIndex] &&
            FlsData->FlsDataChunks[ChunkIndex][IndexInChunk + 1] &&
            !RtlpFindFlsCall(Slot, NULL, FlsData))
        {
            return &FlsData->FlsDataChunks[ChunkIndex][IndexInChunk + 1];
        }
    }

    return NULL;
}

NTSTATUS
WINAPI
DECLSPEC_HOTPATCH
RtlFlsFree(
    _In_ ULONG Index)
{
    HANDLE Thread = NtCurrentTeb()->ClientId.UniqueThread;
    BOOLEAN Needed, Wait;
    HANDLE PreviousThread;
    ULONG ChunkIndex, IndexInChunk;
    PFLS_INFO_CHUNK Chunk;
    PRTLP_FLS_CALL Call;
    PFLS_CALLBACK Slot;
    PVOID *Value;

    RtlEnterCriticalSection(&RtlpFlsLock);

    if (!Index || Index > RtlpFlsData.FlsHighIndex)
    {
        RtlLeaveCriticalSection(&RtlpFlsLock);
        return STATUS_INVALID_PARAMETER;
    }

    ChunkIndex = RtlpFlsChunkIndexFromIndex(Index, &IndexInChunk);
    Chunk = RtlpFlsData.FlsCallbackChunks[ChunkIndex];
    if (!Chunk)
    {
        RtlLeaveCriticalSection(&RtlpFlsLock);
        return STATUS_INVALID_PARAMETER;
    }

    Slot = &Chunk->Callbacks[IndexInChunk];
    Wait = !RtlpWaitCouldDeadlock();
    for (;;)
    {
        RtlpMarkFlsCalls(Thread);
        Needed = RtlpFindFlsCall(Slot, Thread, NULL) || RtlpFlsWaitNeedsCaller(Slot, Thread);
        if (!Wait || Needed || (!RTLP_FLS_FREEING_THREAD(Slot) && !RtlpFindFlsCall(Slot, NULL, NULL)))
            break;
        RtlpWaitForFlsCall(Slot, Thread);
    }

    PreviousThread = RTLP_FLS_FREEING_THREAD(Slot);
    if (!Slot->Callback || (Needed && PreviousThread && PreviousThread != Thread))
    {
        RtlLeaveCriticalSection(&RtlpFlsLock);
        return STATUS_INVALID_PARAMETER;
    }

    RTLP_FLS_FREEING_THREAD(Slot) = Thread;
    RtlpAwaitFlsCalls(Slot, FALSE);

    for (;;)
    {
        Value = RtlpFindFlsValue(Slot, ChunkIndex, IndexInChunk);
        if (Value)
        {
            if (!RtlpRunFlsCallback(Slot, Value, NULL, PreviousThread))
            {
                RtlLeaveCriticalSection(&RtlpFlsLock);
                return STATUS_SUCCESS;
            }
            continue;
        }

        RtlpMarkFlsCalls(Thread);
        if (!Wait || !RtlpAwaitFlsCalls(Slot, TRUE))
            break;
        RtlpWaitForFlsCall(Slot, Thread);
        RtlpAwaitFlsCalls(Slot, FALSE);
    }

    while ((Call = RtlpFindFlsCall(Slot, NULL, NULL)))
    {
        if (Call->ExitingData)
            Call->ExitingData->FlsDataChunks[ChunkIndex][IndexInChunk + 1] = NULL;
        Call->Slot = NULL;
    }

    ASSERT(RTLP_FLS_FREEING_THREAD(Slot) == Thread);
    ASSERT(Chunk->Count > 0);
    Chunk->Count--;
    Slot->Callback = NULL;
    RTLP_FLS_FREEING_THREAD(Slot) = NULL;
    RtlpWakeFlsWaiters();

    RtlLeaveCriticalSection(&RtlpFlsLock);
    return STATUS_SUCCESS;
}

NTSTATUS
WINAPI
DECLSPEC_HOTPATCH
RtlFlsSetValue(
    _In_ ULONG Index,
    _In_opt_ PVOID Data)
{
    ULONG ChunkIndex, IndexInChunk;
    PTEB Teb = NtCurrentTeb();
    PTEB_FLS_DATA FlsData;

    if (!Index || Index >= RTLP_FLS_MAXIMUM_INDEX)
        return STATUS_INVALID_PARAMETER;

    FlsData = Teb->FlsData;
    if (!FlsData)
    {
        FlsData = RtlpAllocateFlsData();
        if (!FlsData)
            return STATUS_NO_MEMORY;

        Teb->FlsData = FlsData;
    }

    ChunkIndex = RtlpFlsChunkIndexFromIndex(Index, &IndexInChunk);
    if (!FlsData->FlsDataChunks[ChunkIndex])
    {
        FlsData->FlsDataChunks[ChunkIndex] = RtlAllocateHeap(RtlGetProcessHeap(),
                                                           HEAP_ZERO_MEMORY,
                                                           (RtlpFlsChunkSize(ChunkIndex) + 1) * sizeof(PVOID));
        if (!FlsData->FlsDataChunks[ChunkIndex])
            return STATUS_NO_MEMORY;
    }

    FlsData->FlsDataChunks[ChunkIndex][IndexInChunk + 1] = Data;
    return STATUS_SUCCESS;
}

NTSTATUS
WINAPI
DECLSPEC_HOTPATCH
RtlFlsGetValue(
    _In_ ULONG Index,
    _Out_ PVOID *Data)
{
    ULONG ChunkIndex, IndexInChunk;
    PTEB_FLS_DATA FlsData;

    if (!Index || Index >= RTLP_FLS_MAXIMUM_INDEX || !(FlsData = NtCurrentTeb()->FlsData))
        return STATUS_INVALID_PARAMETER;

    ChunkIndex = RtlpFlsChunkIndexFromIndex(Index, &IndexInChunk);
    *Data = FlsData->FlsDataChunks[ChunkIndex] ? FlsData->FlsDataChunks[ChunkIndex][IndexInChunk + 1] : NULL;
    return STATUS_SUCCESS;
}

VOID
WINAPI
DECLSPEC_HOTPATCH
RtlProcessFlsData(
    _In_opt_ PVOID FlsDataPointer,
    _In_ ULONG Flags)
{
    PTEB_FLS_DATA FlsData = FlsDataPointer;
    ULONG ChunkIndex, IndexInChunk;
    PFLS_INFO_CHUNK Chunk;

    /* Deleting a fiber passes both flags, its thread goes on */
    if (Flags == 1 && FlsData == NtCurrentTeb()->FlsData)
        RtlpAbandonFlsCalls(NtCurrentTeb()->ClientId.UniqueThread);

    if (!FlsData)
        return;

    if (Flags & 1)
    {
        RtlEnterCriticalSection(&RtlpFlsLock);

        for (ChunkIndex = 0; ChunkIndex < RTL_NUMBER_OF(FlsData->FlsDataChunks); ChunkIndex++)
        {
            Chunk = RtlpFlsData.FlsCallbackChunks[ChunkIndex];
            if (!FlsData->FlsDataChunks[ChunkIndex] || !Chunk || !Chunk->Count)
                continue;

            for (IndexInChunk = 0; IndexInChunk < RtlpFlsChunkSize(ChunkIndex); IndexInChunk++)
            {
                while (FlsData->FlsDataChunks[ChunkIndex][IndexInChunk + 1])
                {
                    RtlpRunFlsCallback(&Chunk->Callbacks[IndexInChunk],
                                       &FlsData->FlsDataChunks[ChunkIndex][IndexInChunk + 1],
                                       FlsData,
                                       NULL);
                }
            }
        }

        FlsData->FlsListEntry.Flink->Blink = FlsData->FlsListEntry.Blink;
        FlsData->FlsListEntry.Blink->Flink = FlsData->FlsListEntry.Flink;

        RtlLeaveCriticalSection(&RtlpFlsLock);
    }

    if (Flags & 2)
    {
        for (ChunkIndex = 0; ChunkIndex < RTL_NUMBER_OF(FlsData->FlsDataChunks); ChunkIndex++)
        {
            if (FlsData->FlsDataChunks[ChunkIndex])
                RtlFreeHeap(RtlGetProcessHeap(), 0, FlsData->FlsDataChunks[ChunkIndex]);
        }

        RtlFreeHeap(RtlGetProcessHeap(), 0, FlsData);
    }
}
