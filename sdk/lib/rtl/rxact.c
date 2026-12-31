/*
 * PROJECT:     ReactOS Runtime Library (RTL)
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Registry Transaction API
 * COPYRIGHT:   Copyright 2014 Timo Kreuzer <timo.kreuzer@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <ndk/cmfuncs.h>
#define NDEBUG
#include <debug.h>

#define TAG_RXACT 'aXtR'
#define RXACT_REVISION 1
#define RXACT_INITIAL_SIZE 0x4000
#define RXACT_DELETE 1
#define RXACT_SET_VALUE 2

typedef struct _RXACT_INFO
{
    ULONG Revision;
    ULONG Reserved[2];
} RXACT_INFO;

typedef struct _RXACT_LOG
{
    ULONG OperationCount;
    ULONG LogSize;
    ULONG LogSizeInUse;
    ULONG Reserved;
} RXACT_LOG, *PRXACT_LOG;

/* The names and the value are stored behind the action, as offsets from the start of the log */
typedef struct _RXACT_ACTION
{
    ULONG Size;
    ULONG Operation;
    UNICODE_STRING SubKeyName;
    UNICODE_STRING AttributeName;
    HANDLE KeyHandle;
    ULONG ValueType;
    ULONG ValueSize;
    ULONG_PTR Value;
} RXACT_ACTION, *PRXACT_ACTION;

typedef struct _RXACT_CONTEXT
{
    HANDLE RootDirectory;
    HANDLE KeyHandle;
    BOOLEAN HandlesValid;
    PRXACT_LOG Log;
} RXACT_CONTEXT, *PRXACT_CONTEXT;

C_ASSERT(sizeof(RXACT_INFO) == 12);
C_ASSERT(sizeof(RXACT_LOG) == 16);
C_ASSERT(sizeof(PVOID) != sizeof(ULONG64) || sizeof(RXACT_ACTION) == 0x40);

static const UNICODE_STRING RXactKeyName = RTL_CONSTANT_STRING(L"RXACT");
static const UNICODE_STRING RXactLogName = RTL_CONSTANT_STRING(L"Log");
static const UNICODE_STRING RXactNoName = { 0, 0, NULL };

static
BOOLEAN
RXactpRangeInside(
    _In_ ULONG_PTR Offset,
    _In_ ULONG Size,
    _In_ ULONG_PTR Start,
    _In_ ULONG_PTR End)
{
    return Offset >= Start && Offset <= End && Size <= End - Offset;
}

static
BOOLEAN
RXactpValidAction(
    _In_ const RXACT_LOG *Log,
    _In_ ULONG Offset)
{
    const RXACT_ACTION *Action = (const RXACT_ACTION *)((const UCHAR *)Log + Offset);
    ULONG_PTR Start = (ULONG_PTR)Offset + sizeof(*Action), End;

    if (Log->LogSizeInUse - Offset < sizeof(*Action) || Action->Size < sizeof(*Action) ||
        Action->Size > Log->LogSizeInUse - Offset || Action->Size % sizeof(ULONG64) != 0)
    {
        return FALSE;
    }

    End = (ULONG_PTR)Offset + Action->Size;
    return RXactpRangeInside((ULONG_PTR)Action->SubKeyName.Buffer, Action->SubKeyName.Length, Start, End) &&
           RXactpRangeInside((ULONG_PTR)Action->AttributeName.Buffer, Action->AttributeName.Length, Start, End) &&
           (Action->Operation != RXACT_SET_VALUE || RXactpRangeInside(Action->Value, Action->ValueSize, Start, End));
}

static
NTSTATUS
RXactpOpenTarget(
    _In_ PRXACT_CONTEXT Context,
    _In_ const RXACT_ACTION *Action,
    _In_ PUNICODE_STRING SubKeyName,
    _Out_ PHANDLE Key)
{
    OBJECT_ATTRIBUTES ObjectAttributes;

    InitializeObjectAttributes(&ObjectAttributes, SubKeyName, OBJ_CASE_INSENSITIVE, Context->RootDirectory, NULL);
    if (Action->Operation == RXACT_DELETE)
        return ZwOpenKey(Key, DELETE, &ObjectAttributes);
    return ZwCreateKey(Key, KEY_WRITE, &ObjectAttributes, 0, NULL, 0, NULL);
}

static
NTSTATUS
RXactpPerformAction(
    _In_ PRXACT_CONTEXT Context,
    _In_ ULONG Offset)
{
    PUCHAR Base = (PUCHAR)Context->Log;
    PRXACT_ACTION Action = (PRXACT_ACTION)(Base + Offset);
    UNICODE_STRING SubKeyName = Action->SubKeyName, AttributeName = Action->AttributeName;
    BOOLEAN Opened = Action->KeyHandle == INVALID_HANDLE_VALUE;
    HANDLE Key = Action->KeyHandle;
    NTSTATUS Status;

    SubKeyName.Buffer = (PWSTR)(Base + (ULONG_PTR)SubKeyName.Buffer);
    AttributeName.Buffer = (PWSTR)(Base + (ULONG_PTR)AttributeName.Buffer);
    if (Opened)
    {
        Status = RXactpOpenTarget(Context, Action, &SubKeyName, &Key);
        if (Status == STATUS_OBJECT_NAME_NOT_FOUND && Action->Operation == RXACT_DELETE)
            return STATUS_SUCCESS;
        if (!NT_SUCCESS(Status))
            return Status;
    }

    if (Action->Operation == RXACT_DELETE)
        Status = ZwDeleteKey(Key);
    else
        Status = ZwSetValueKey(Key, &AttributeName, 0, Action->ValueType, Base + Action->Value, Action->ValueSize);

    if (Opened)
        ZwClose(Key);
    return Status;
}

static
NTSTATUS
RXactpCommit(
    _In_ PRXACT_CONTEXT Context)
{
    PRXACT_LOG Log = Context->Log;
    ULONG Index, Offset = sizeof(*Log);
    PRXACT_ACTION Action;
    NTSTATUS Status;

    for (Index = 0; Index < Log->OperationCount; Index++)
    {
        if (!RXactpValidAction(Log, Offset))
            return STATUS_INVALID_PARAMETER;
        Action = (PRXACT_ACTION)((PUCHAR)Log + Offset);
        if (Action->Operation != RXACT_DELETE && Action->Operation != RXACT_SET_VALUE)
            return STATUS_INVALID_PARAMETER;

        Status = RXactpPerformAction(Context, Offset);
        if (!NT_SUCCESS(Status))
            return Status;
        Offset += Action->Size;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlStartRXact(
    _Inout_ PRXACT_CONTEXT Context)
{
    PRXACT_LOG Log;

    if (Context->Log != NULL)
        return STATUS_RXACT_INVALID_STATE;

    Log = RtlpAllocateMemory(RXACT_INITIAL_SIZE, TAG_RXACT);
    if (Log == NULL)
        return STATUS_NO_MEMORY;

    Log->OperationCount = 0;
    Log->LogSize = RXACT_INITIAL_SIZE;
    Log->LogSizeInUse = sizeof(*Log);
    Log->Reserved = 0;
    Context->Log = Log;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlAbortRXact(
    _Inout_ PRXACT_CONTEXT Context)
{
    if (Context->Log == NULL)
        return STATUS_RXACT_INVALID_STATE;

    RtlpFreeMemory(Context->Log, TAG_RXACT);
    Context->Log = NULL;
    return STATUS_SUCCESS;
}

static
NTSTATUS
RXactpReserve(
    _Inout_ PRXACT_CONTEXT Context,
    _In_ ULONG Size)
{
    PRXACT_LOG Log = Context->Log, Larger;
    ULONG NewSize = Log->LogSize;

    ASSERT(Log->LogSizeInUse <= Log->LogSize);
    while (NewSize - Log->LogSizeInUse < Size)
    {
        if (NewSize > MAXLONG)
            return STATUS_NO_MEMORY;
        NewSize *= 2;
    }
    if (NewSize == Log->LogSize)
        return STATUS_SUCCESS;

    Larger = RtlpAllocateMemory(NewSize, TAG_RXACT);
    if (Larger == NULL)
        return STATUS_NO_MEMORY;
    RtlCopyMemory(Larger, Log, Log->LogSizeInUse);
    Larger->LogSize = NewSize;
    RtlpFreeMemory(Log, TAG_RXACT);
    Context->Log = Larger;
    return STATUS_SUCCESS;
}

static
ULONG
RXactpAppend(
    _Inout_ PRXACT_LOG Log,
    _Inout_ PULONG Offset,
    _In_reads_bytes_opt_(Size) const VOID *Data,
    _In_ ULONG Size)
{
    ULONG Start = *Offset, Padded = (ULONG)ROUND_UP(Size, sizeof(ULONG));

    RtlCopyMemory((PUCHAR)Log + Start, Data, Size);
    RtlZeroMemory((PUCHAR)Log + Start + Size, Padded - Size);
    *Offset = Start + Padded;
    return Start;
}

NTSTATUS
NTAPI
RtlAddAttributeActionToRXact(
    _Inout_ PRXACT_CONTEXT Context,
    _In_ ULONG Operation,
    _In_ PUNICODE_STRING SubKeyName,
    _In_ HANDLE KeyHandle,
    _In_ PUNICODE_STRING AttributeName,
    _In_ ULONG NewValueType,
    _In_reads_bytes_opt_(NewValueLength) PVOID NewValue,
    _In_ ULONG NewValueLength)
{
    ULONG Names, Size, Offset, Stored = Operation == RXACT_SET_VALUE ? NewValueLength : 0;
    PRXACT_ACTION Action;
    PRXACT_LOG Log;
    NTSTATUS Status;

    if (Context->Log == NULL)
        return STATUS_RXACT_INVALID_STATE;
    if (Operation != RXACT_DELETE && Operation != RXACT_SET_VALUE)
        return STATUS_INVALID_PARAMETER;

    Names = (ULONG)(ROUND_UP(SubKeyName->Length, sizeof(ULONG)) + ROUND_UP(AttributeName->Length, sizeof(ULONG)));
    if (Stored > MAXLONG - Names - sizeof(*Action) - sizeof(ULONG64))
        return STATUS_NO_MEMORY;
    Size = (ULONG)ROUND_UP(sizeof(*Action) + Names + ROUND_UP(Stored, sizeof(ULONG)), sizeof(ULONG64));
    Status = RXactpReserve(Context, Size);
    if (!NT_SUCCESS(Status))
        return Status;

    Log = Context->Log;
    Offset = Log->LogSizeInUse;
    Action = (PRXACT_ACTION)((PUCHAR)Log + Offset);
    RtlZeroMemory(Action, sizeof(*Action));
    Action->Size = Size;
    Action->Operation = Operation;
    Action->SubKeyName = *SubKeyName;
    Action->AttributeName = *AttributeName;
    Action->KeyHandle = KeyHandle;
    Action->ValueType = NewValueType;
    Action->ValueSize = NewValueLength;

    Offset += sizeof(*Action);
    Action->SubKeyName.Buffer = (PWSTR)(ULONG_PTR)RXactpAppend(Log, &Offset, SubKeyName->Buffer, SubKeyName->Length);
    Action->AttributeName.Buffer = (PWSTR)(ULONG_PTR)RXactpAppend(Log, &Offset, AttributeName->Buffer, AttributeName->Length);
    if (Operation == RXACT_SET_VALUE)
        Action->Value = RXactpAppend(Log, &Offset, NewValue, NewValueLength);

    ASSERT(Offset <= Log->LogSizeInUse + Size);
    Log->LogSizeInUse += Size;
    Log->OperationCount++;
    ASSERT(Log->LogSizeInUse <= Log->LogSize);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlAddActionToRXact(
    _Inout_ PRXACT_CONTEXT Context,
    _In_ ULONG Operation,
    _In_ PUNICODE_STRING SubKeyName,
    _In_ ULONG NewKeyValueType,
    _In_reads_bytes_opt_(NewKeyValueLength) PVOID NewKeyValue,
    _In_ ULONG NewKeyValueLength)
{
    return RtlAddAttributeActionToRXact(Context, Operation, SubKeyName, INVALID_HANDLE_VALUE, (PUNICODE_STRING)&RXactNoName,
                                        NewKeyValueType, NewKeyValue, NewKeyValueLength);
}

/* The log is on disk before the first action runs, so a crash in between is repaired by the next initialization */
static
NTSTATUS
RXactpApply(
    _Inout_ PRXACT_CONTEXT Context,
    _In_ BOOLEAN Flush)
{
    NTSTATUS Status, DeleteStatus;

    if (Context->Log == NULL)
        return STATUS_RXACT_INVALID_STATE;

    Status = ZwSetValueKey(Context->KeyHandle, (PUNICODE_STRING)&RXactLogName, 0, REG_NONE, Context->Log,
                           Context->Log->LogSizeInUse);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Flush)
    {
        Status = ZwFlushKey(Context->KeyHandle);
        if (!NT_SUCCESS(Status))
        {
            ZwDeleteValueKey(Context->KeyHandle, (PUNICODE_STRING)&RXactLogName);
            return Status;
        }
    }

    Status = RXactpCommit(Context);
    DeleteStatus = ZwDeleteValueKey(Context->KeyHandle, (PUNICODE_STRING)&RXactLogName);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!NT_SUCCESS(DeleteStatus))
        return DeleteStatus;
    return RtlAbortRXact(Context);
}

NTSTATUS
NTAPI
RtlApplyRXactNoFlush(
    _Inout_ PRXACT_CONTEXT Context)
{
    return RXactpApply(Context, FALSE);
}

NTSTATUS
NTAPI
RtlApplyRXact(
    _Inout_ PRXACT_CONTEXT Context)
{
    return RXactpApply(Context, TRUE);
}

static
NTSTATUS
RXactpReadValue(
    _In_ HANDLE Key,
    _In_ const UNICODE_STRING *Name,
    _Outptr_ PKEY_VALUE_PARTIAL_INFORMATION *Value)
{
    PKEY_VALUE_PARTIAL_INFORMATION Buffer = NULL;
    ULONG Size = 0;
    NTSTATUS Status;

    for (;;)
    {
        Status = ZwQueryValueKey(Key, (PUNICODE_STRING)Name, KeyValuePartialInformation, Buffer, Size, &Size);
        if (NT_SUCCESS(Status))
        {
            ASSERT(Buffer != NULL);
            *Value = Buffer;
            return STATUS_SUCCESS;
        }
        if (Buffer != NULL)
            RtlpFreeMemory(Buffer, TAG_RXACT);
        if (Status != STATUS_BUFFER_TOO_SMALL && Status != STATUS_BUFFER_OVERFLOW)
            return Status;
        Buffer = RtlpAllocateMemory(Size, TAG_RXACT);
        if (Buffer == NULL)
            return STATUS_NO_MEMORY;
    }
}

static
NTSTATUS
RXactpCheckRevision(
    _In_ HANDLE Key)
{
    PKEY_VALUE_PARTIAL_INFORMATION Value;
    NTSTATUS Status;

    Status = RXactpReadValue(Key, &RXactNoName, &Value);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Value->DataLength > sizeof(RXACT_INFO))
        Status = STATUS_BUFFER_OVERFLOW;
    else if (Value->DataLength != sizeof(RXACT_INFO) || *(ULONG UNALIGNED *)Value->Data != RXACT_REVISION)
        Status = STATUS_UNKNOWN_REVISION;
    RtlpFreeMemory(Value, TAG_RXACT);
    return Status;
}

static
NTSTATUS
RXactpRecover(
    _Inout_ PRXACT_CONTEXT Context,
    _In_ BOOLEAN Commit)
{
    PKEY_VALUE_PARTIAL_INFORMATION Value;
    PRXACT_LOG Log;
    ULONG Size;
    NTSTATUS Status;

    Status = RXactpReadValue(Context->KeyHandle, &RXactLogName, &Value);
    if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
        return STATUS_SUCCESS;
    if (!NT_SUCCESS(Status))
        return Status;

    if (!Commit)
    {
        RtlpFreeMemory(Value, TAG_RXACT);
        return STATUS_RXACT_COMMIT_NECESSARY;
    }

    Size = (ULONG)ROUND_UP(max(Value->DataLength, sizeof(*Log)), sizeof(ULONG64));
    Log = RtlpAllocateMemory(Size, TAG_RXACT);
    if (Log == NULL)
    {
        RtlpFreeMemory(Value, TAG_RXACT);
        return STATUS_NO_MEMORY;
    }
    RtlZeroMemory(Log, Size);
    RtlCopyMemory(Log, Value->Data, Value->DataLength);
    RtlpFreeMemory(Value, TAG_RXACT);
    Log->LogSize = Size;
    Log->LogSizeInUse = Size;

    Context->Log = Log;
    Status = RXactpCommit(Context);
    if (NT_SUCCESS(Status))
        Status = ZwDeleteValueKey(Context->KeyHandle, (PUNICODE_STRING)&RXactLogName);
    if (!NT_SUCCESS(Status))
    {
        Context->HandlesValid = FALSE;
        return Status;
    }
    return RtlAbortRXact(Context);
}

/* Once the key is open the context goes to the caller, even when the state in the key is refused */
NTSTATUS
NTAPI
RtlInitializeRXact(
    _In_ HANDLE RootDirectory,
    _In_ BOOLEAN Commit,
    _Outptr_ PRXACT_CONTEXT *OutContext)
{
    static const RXACT_INFO Info = { RXACT_REVISION };
    OBJECT_ATTRIBUTES ObjectAttributes;
    PRXACT_CONTEXT Context;
    ULONG Disposition;
    HANDLE Key;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, (PUNICODE_STRING)&RXactKeyName, OBJ_CASE_INSENSITIVE | OBJ_OPENIF,
                               RootDirectory, NULL);
    Status = ZwCreateKey(&Key, KEY_READ | KEY_WRITE | DELETE, &ObjectAttributes, 0, NULL, 0, &Disposition);
    if (!NT_SUCCESS(Status))
        return Status;

    Context = RtlpAllocateMemory(sizeof(*Context), TAG_RXACT);
    if (Context == NULL)
    {
        ZwClose(Key);
        return STATUS_NO_MEMORY;
    }
    Context->RootDirectory = RootDirectory;
    Context->KeyHandle = Key;
    Context->HandlesValid = TRUE;
    Context->Log = NULL;
    *OutContext = Context;

    if (Disposition == REG_CREATED_NEW_KEY)
    {
        Status = ZwSetValueKey(Key, (PUNICODE_STRING)&RXactNoName, 0, REG_NONE, (PVOID)&Info, sizeof(Info));
        return NT_SUCCESS(Status) ? STATUS_RXACT_STATE_CREATED : Status;
    }

    Status = RXactpCheckRevision(Key);
    if (!NT_SUCCESS(Status))
        return Status;
    return RXactpRecover(Context, Commit);
}
