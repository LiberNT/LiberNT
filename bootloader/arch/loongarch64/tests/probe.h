/*
 * PROJECT:     LiberNT Kernel tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Record the user exception and the first instruction fetch in each test image
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _KI_PROBE_EXCEPTION
{
    ULONG64 Pc;
    ULONG64 Address;
    ULONG64 Reason;
    ULONG64 Landing;
    NTSTATUS Status;
} KI_PROBE_EXCEPTION;

typedef struct _KI_BOOT_KEYS
{
    ULONG Cells[16];
    ULONG Opened;
    ULONG Closed;
    ULONG Queries;
    ULONG Enumerations;
} KI_BOOT_KEYS;

typedef struct _KI_BOOT_FILES
{
    PVOID Handles[4];
    ULONG Opened;
    ULONG Closed;
    ULONG Reads;
    ULONG Queries;
    ULONG Crc;
    ULONG64 Bytes;
    ULONG AttributeQueries;
    ULONG AttributesFound;
    ULONG FirstAttributes;
    ULONG64 FirstTimes[4];
} KI_BOOT_FILES;

typedef struct _KI_PROBE_RESULT
{
    ULONG64 Mode;
    ULONG64 Status;
    ULONG64 Pc;
    ULONG64 Address;
    ULONG64 Value;
    ULONG64 FirstServicePc;
    ULONG64 UserSp;
    ULONG64 Fetch[2];
    ULONG64 Load;
    ULONG64 Store;
    NTSTATUS FaultStatus;
    ULONG64 LibraryBase;
    ULONG64 LibrarySize;
    ULONG64 StackBase;
    ULONG64 StackLimit;
    ULONG64 StackBottom;
    ULONG64 Teb;
    ULONG64 GuardFaults;
    ULONG64 ReleasedPages;
    ULONG64 ExitCaller;
    NTSTATUS ExitStatus;
    BOOLEAN Terminated;
    ULONG64 Continuations;
    ULONG64 ResumePc;
    ULONG64 Dispatcher;
    ULONG64 Dispatches;
    KI_PROBE_EXCEPTION Exceptions[2];
    KI_BOOT_KEYS Keys;
    KI_BOOT_FILES Files;
} KI_PROBE_RESULT;

static inline VOID
KiRecordProbeFetch(KI_PROBE_RESULT *Result, ULONG64 Address)
{
    ASSERT(Result != NULL);
    if (!Result->Fetch[0])
        Result->Fetch[0] = Address;
    else if (!Result->Fetch[1] && Address - Result->LibraryBase < Result->LibrarySize)
        Result->Fetch[1] = Address;
}

static inline NTSTATUS
KiApplyProbeImports(ULONG ImportOffset, ULONG ImportCount, const ULONG64 *Targets, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    ULONG64 End = ImportOffset + (ULONG64)ImportCount * sizeof(ULONG64);
    ULONG64 First, Last;
    PULONG64 Thunk;
    ULONG Index;

    ASSERT(Buffer != NULL);
    if (!ImportCount || !Length || Offset >= End)
        return STATUS_SUCCESS;
    /* IAT pages can fault in any order. */
    First = Offset < ImportOffset ? ImportOffset : Offset;
    Last = Offset + Length < End ? Offset + Length : End;
    if (First >= Last)
        return STATUS_SUCCESS;
    Thunk = (PULONG64)((PUCHAR)Buffer + (First - Offset));
    if (!Targets || (ImportOffset | First | Last | (ULONG_PTR)Thunk) & (sizeof(*Thunk) - 1))
        return STATUS_INVALID_IMAGE_FORMAT;
    for (Index = 0; Index < (Last - First) / sizeof(*Thunk); ++Index)
        Thunk[Index] = Targets[(First - ImportOffset) / sizeof(*Thunk) + Index];
    return STATUS_SUCCESS;
}
