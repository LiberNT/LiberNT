/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Native process and private environment blocks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

/* Entry lengths exclude the separator and terminators. A leading '='
 * belongs to a drive name. The first empty string ends the block. */
typedef struct
{
    PCWSTR Name;
    SIZE_T NameLength;
    PCWSTR Value;
    SIZE_T ValueLength;
} RTL_ENV_ENTRY;

static PCWSTR
RtlpReadVariable(PCWSTR Start, RTL_ENV_ENTRY *Entry)
{
    PCWSTR End = Start + 1;

    ASSERT(*Start != 0);
    while (*End && *End != L'=')
        ++End;
    Entry->Name = Start;
    Entry->NameLength = End - Start;
    Entry->Value = *End ? End + 1 : NULL;
    Entry->ValueLength = Entry->Value ? wcslen(Entry->Value) : 0;
    return Entry->Value ? Entry->Value + Entry->ValueLength + 1 : End + 1;
}

static SIZE_T
RtlpEnvironmentUnits(PCWSTR Block)
{
    PCWSTR End = Block;

    if (!Block)
        return 0;
    while (*End)
        End += wcslen(End) + 1;
    return End - Block + 1;
}

static BOOLEAN
RtlpFindVariable(PCWSTR Block, PCWSTR Name, SIZE_T Length, RTL_ENV_ENTRY *Entry)
{
    /* A block installed as a whole need not be sorted and can contain
     * multiple spellings of a key. The first matching entry wins. */
    while (Block && *Block)
    {
        Block = RtlpReadVariable(Block, Entry);
        if (Entry->Value && Entry->NameLength == Length &&
            !RtlCompareUnicodeStrings(Entry->Name, Length, Name, Length, TRUE))
            return TRUE;
    }
    return FALSE;
}

NTSTATUS
NTAPI
RtlCreateEnvironment(_In_ BOOLEAN Inherit, _Out_ PWSTR *Environment)
{
    PCWSTR Source = NULL;
    PWSTR Copy = NULL;
    SIZE_T Units;

    if (Inherit)
        RtlAcquirePebLock();
    _SEH2_TRY
    {
        if (Inherit)
            Source = NtCurrentPeb()->ProcessParameters->Environment;
        Units = RtlpEnvironmentUnits(Source);
        Copy = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, max(Units, 2) * sizeof(WCHAR));
        if (Copy && Units)
            RtlCopyMemory(Copy, Source, Units * sizeof(WCHAR));
    }
    _SEH2_FINALLY
    {
        if (Inherit)
            RtlReleasePebLock();
    }
    _SEH2_END;

    *Environment = Copy;
    return Copy ? STATUS_SUCCESS : STATUS_NO_MEMORY;
}

NTSTATUS
NTAPI
RtlDestroyEnvironment(_In_ PWSTR Environment)
{
    if (Environment)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Environment);
    return STATUS_SUCCESS;
}

/* The process parameters and their block are published under the PEB lock.
 * A private block belongs to its caller and requires no process lock. */
static PWSTR
RtlpInstallEnvironment(PWSTR Block, SIZE_T Size)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters = NtCurrentPeb()->ProcessParameters;
    PWSTR Old = Parameters->Environment;

    Parameters->Environment = Block;
    Parameters->EnvironmentSize = Size;
    ++Parameters->EnvironmentVersion;
    return Old;
}

VOID
NTAPI
RtlSetCurrentEnvironment(_In_ PWSTR NewEnvironment, _Out_opt_ PWSTR *OldEnvironment)
{
    PWSTR Old;

    RtlAcquirePebLock();
    _SEH2_TRY
    {
        Old = RtlpInstallEnvironment(NewEnvironment,
                                     NewEnvironment ? RtlSizeHeap(RtlGetProcessHeap(), 0, NewEnvironment) : 0);
        if (OldEnvironment)
            *OldEnvironment = Old;
        else if (Old != NewEnvironment)
            RtlDestroyEnvironment(Old);
    }
    _SEH2_FINALLY
    {
        RtlReleasePebLock();
    }
    _SEH2_END;
}

NTSTATUS
NTAPI
RtlSetEnvironmentStrings(_In_reads_bytes_(Bytes) PCWSTR Block, _In_ ULONG Bytes)
{
    PWSTR Copy, Old;

    if (!Block && Bytes)
        return STATUS_INVALID_PARAMETER;
    if ((SIZE_T)Bytes > MAXSIZE_T - 2 * sizeof(WCHAR))
        return STATUS_INTEGER_OVERFLOW;

    /* Stage the complete counted block before replacing the process copy.
     * Keep an empty entry at the end even for a count without a terminator. */
    Copy = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)Bytes + 2 * sizeof(WCHAR));
    if (!Copy)
        return STATUS_NO_MEMORY;
    RtlAcquirePebLock();
    _SEH2_TRY
    {
        if (Bytes)
            RtlCopyMemory(Copy, Block, Bytes);
        Old = RtlpInstallEnvironment(Copy, Bytes);
        Copy = NULL;
        RtlDestroyEnvironment(Old);
    }
    _SEH2_FINALLY
    {
        RtlReleasePebLock();
        if (Copy)
            RtlDestroyEnvironment(Copy);
    }
    _SEH2_END;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlQueryEnvironmentVariable(
    _In_opt_ PWSTR Environment,
    _In_reads_(NameLength) PCWSTR Name,
    _In_ SIZE_T NameLength,
    _Out_writes_opt_(Capacity) PWSTR Value,
    _In_ SIZE_T Capacity,
    _Out_opt_ PSIZE_T ReturnLength)
{
    RTL_ENV_ENTRY Entry;
    PCWSTR Block = Environment;
    NTSTATUS Status = STATUS_VARIABLE_NOT_FOUND;
    SIZE_T Length = 0;

    if (!Environment)
        RtlAcquirePebLock();
    _SEH2_TRY
    {
        if (!Environment)
            Block = NtCurrentPeb()->ProcessParameters->Environment;
        if (NameLength && RtlpFindVariable(Block, Name, NameLength, &Entry))
        {
            Length = Entry.ValueLength;
            if (!Value || Capacity <= Length)
            {
                if (Value && Capacity)
                    *Value = 0;
                ++Length;
                Status = STATUS_BUFFER_TOO_SMALL;
            }
            else
            {
                RtlMoveMemory(Value, Entry.Value, (Length + 1) * sizeof(WCHAR));
                Status = STATUS_SUCCESS;
            }
        }
    }
    _SEH2_FINALLY
    {
        if (!Environment)
            RtlReleasePebLock();
    }
    _SEH2_END;
    if (ReturnLength)
        *ReturnLength = Length;
    return Status;
}

NTSTATUS
NTAPI
RtlQueryEnvironmentVariable_U(
    _In_opt_ PWSTR Environment,
    _In_ PCUNICODE_STRING Name,
    _Out_ PUNICODE_STRING Value)
{
    SIZE_T Length;
    NTSTATUS Status;

    Status = RtlQueryEnvironmentVariable(Environment, Name->Buffer, Name->Length / sizeof(WCHAR),
                                         Value->Buffer, Value->MaximumLength / sizeof(WCHAR), &Length);
    if (Status == STATUS_BUFFER_TOO_SMALL)
    {
        ASSERT(Length > 0);
        --Length;
    }
    Value->Length = (USHORT)(min(Length, MAXUSHORT / sizeof(WCHAR)) * sizeof(WCHAR));
    return Status;
}

static NTSTATUS
RtlpChangeVariable(PWSTR *Environment, PCUNICODE_STRING Name, PCUNICODE_STRING Value, BOOLEAN Current)
{
    RTL_ENV_ENTRY Entry;
    PWSTR Block = *Environment;
    PCWSTR Scan = Block, Key = Name->Buffer;
    SIZE_T KeyLength = Name->Length / sizeof(WCHAR);
    SIZE_T Offset = MAXSIZE_T, Remove = 0, Add = 0;
    SIZE_T Units, Needed, Bytes, Capacity, Tail;
    PWSTR Target, Out;

    /* Find the existing entry before choosing an insertion point. An
     * unsorted block may have an exact match beyond the first larger key. */
    while (Scan && *Scan)
    {
        LONG Order;

        Scan = RtlpReadVariable(Scan, &Entry);
        if (!Entry.Value)
            continue;
        Order = RtlCompareUnicodeStrings(Entry.Name, Entry.NameLength, Key, KeyLength, TRUE);
        if (!Order)
        {
            Key = Entry.Name;
            Offset = Entry.Name - Block;
            Remove = Scan - Entry.Name;
            break;
        }
        if (Order > 0 && Offset == MAXSIZE_T)
            Offset = Entry.Name - Block;
    }

    if (!Value && !Remove)
    {
        if (Current)
            ++NtCurrentPeb()->ProcessParameters->EnvironmentVersion;
        return STATUS_SUCCESS;
    }
    Units = Block ? RtlpEnvironmentUnits(Block) : 1;
    if (Offset == MAXSIZE_T)
        Offset = Units - 1;
    if (Value)
        Add = KeyLength + Value->Length / sizeof(WCHAR) + 2;
    ASSERT(Offset + Remove < Units);
    if (Units - Remove > MAXSIZE_T / sizeof(WCHAR) - Add)
        return STATUS_INTEGER_OVERFLOW;

    Needed = Units - Remove + Add;
    Bytes = Needed * sizeof(WCHAR);
    Capacity = Current ? NtCurrentPeb()->ProcessParameters->EnvironmentSize : Units * sizeof(WCHAR);
    Target = Block;
    /* When an input string aliases the block, keep the old storage alive
     * until both inputs have been copied to their final locations. */
    if (!Block || Bytes > Capacity ||
        (Value && (ULONG_PTR)Value->Buffer - (ULONG_PTR)Block < Units * sizeof(WCHAR)) ||
        (!Remove && (ULONG_PTR)Key - (ULONG_PTR)Block < Units * sizeof(WCHAR)))
    {
        Target = RtlAllocateHeap(RtlGetProcessHeap(), 0, max(Bytes, 2 * sizeof(WCHAR)));
        if (!Target)
            return STATUS_NO_MEMORY;
        if (Offset)
            RtlCopyMemory(Target, Block, Offset * sizeof(WCHAR));
    }

    Out = Target + Offset;
    Tail = Units - Offset - Remove;
    if (Block)
        RtlMoveMemory(Out + Add, Block + Offset + Remove, Tail * sizeof(WCHAR));
    else
        Out[Add] = 0;
    if (Value)
    {
        if (!Remove || Target != Block)
            RtlCopyMemory(Out, Key, Name->Length);
        Out[KeyLength] = L'=';
        if (Value->Length)
            RtlCopyMemory(Out + KeyLength + 1, Value->Buffer, Value->Length);
        Out[Add - 1] = 0;
    }
    if (Needed == 1)
    {
        ASSERT(Remove > 0);
        Target[1] = 0;
    }
    ASSERT(Target[Needed - 1] == 0);

    if (Target != Block)
    {
        if (Current)
            RtlpInstallEnvironment(Target, Bytes);
        else
            *Environment = Target;
        RtlDestroyEnvironment(Block);
    }
    if (Current)
        ++NtCurrentPeb()->ProcessParameters->EnvironmentVersion;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlSetEnvironmentVariable(
    _In_z_ PWSTR *Environment,
    _In_ PUNICODE_STRING Name,
    _In_ PUNICODE_STRING Value)
{
    SIZE_T Index;
    NTSTATUS Status;

    if (!Name || !Name->Length || (Name->Length % sizeof(WCHAR)) ||
        (Value && (Value->Length % sizeof(WCHAR))))
        return STATUS_INVALID_PARAMETER;
    for (Index = 1; Index < Name->Length / sizeof(WCHAR); ++Index)
    {
        if (Name->Buffer[Index] == L'=')
            return STATUS_INVALID_PARAMETER;
    }

    if (Environment)
        return RtlpChangeVariable(Environment, Name, Value, FALSE);

    RtlAcquirePebLock();
    _SEH2_TRY
    {
        Status = RtlpChangeVariable(&NtCurrentPeb()->ProcessParameters->Environment, Name, Value, TRUE);
    }
    _SEH2_FINALLY
    {
        RtlReleasePebLock();
    }
    _SEH2_END;
    return Status;
}

static NTSTATUS
RtlpExpandBlock(PCWSTR Block, PCWSTR Source, SIZE_T Length, PWSTR Output, SIZE_T Capacity, PSIZE_T Required)
{
    SIZE_T Index = 0, Written = 0, Total = 1;
    RTL_ENV_ENTRY Entry;

    /* Count the full result even after the output fills. Each replacement
     * is indivisible, so a later short one can still fit after a miss. */
    while (Index < Length)
    {
        if (Source[Index] == L'%')
        {
            SIZE_T End = Index + 1;

            while (End < Length && Source[End] != L'%')
                ++End;
            if (End < Length && End > Index + 1 &&
                RtlpFindVariable(Block, Source + Index + 1, End - Index - 1, &Entry))
            {
                if (Entry.ValueLength > MAXSIZE_T - Total)
                    return STATUS_INTEGER_OVERFLOW;
                Total += Entry.ValueLength;
                if (Entry.ValueLength < Capacity - Written)
                {
                    RtlMoveMemory(Output + Written, Entry.Value, (Entry.ValueLength + 1) * sizeof(WCHAR));
                    Written += Entry.ValueLength;
                }
                else if (Written < Capacity)
                {
                    Output[Written] = 0;
                }
                Index = End + 1;
                continue;
            }
        }

        if (Total == MAXSIZE_T)
            return STATUS_INTEGER_OVERFLOW;
        if (Total < Capacity)
            Output[Written++] = Source[Index];
        ++Total;
        ++Index;
    }

    *Required = Total;
    if (Total > Capacity)
        return STATUS_BUFFER_TOO_SMALL;
    ASSERT(Written + 1 == Total);
    Output[Written] = 0;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlExpandEnvironmentStrings(
    _In_opt_ PVOID Environment,
    _In_reads_(SourceLength) PCWSTR Source,
    _In_ SIZE_T SourceLength,
    _Out_writes_(DestinationLength) PWSTR Destination,
    _In_ SIZE_T DestinationLength,
    _Out_opt_ PSIZE_T ReturnLength)
{
    PCWSTR Block = Environment;
    SIZE_T Required = 0;
    NTSTATUS Status;

    if (!Environment)
        RtlAcquirePebLock();
    _SEH2_TRY
    {
        if (!Environment)
            Block = NtCurrentPeb()->ProcessParameters->Environment;
        Status = RtlpExpandBlock(Block, Source, SourceLength, Destination, Destination ? DestinationLength : 0, &Required);
    }
    _SEH2_FINALLY
    {
        if (!Environment)
            RtlReleasePebLock();
    }
    _SEH2_END;
    if (ReturnLength)
        *ReturnLength = Required;
    return Status;
}

NTSTATUS
NTAPI
RtlExpandEnvironmentStrings_U(
    _In_z_ PWSTR Environment,
    _In_ PUNICODE_STRING Source,
    _Inout_ PUNICODE_STRING Destination,
    _Out_ PULONG Length)
{
    SIZE_T Required;
    NTSTATUS Status;

    Status = RtlExpandEnvironmentStrings(Environment, Source->Buffer, Source->Length / sizeof(WCHAR),
                                         Destination->Buffer, Destination->MaximumLength / sizeof(WCHAR), &Required);
    if (Required > MAXULONG / sizeof(WCHAR))
        return STATUS_INTEGER_OVERFLOW;
    if (Length)
        *Length = (ULONG)(Required * sizeof(WCHAR));
    if (NT_SUCCESS(Status))
    {
        ASSERT(Required != 0);
        ASSERT(Required <= Destination->MaximumLength / sizeof(WCHAR));
        Destination->Length = (USHORT)((Required - 1) * sizeof(WCHAR));
    }
    return Status;
}
