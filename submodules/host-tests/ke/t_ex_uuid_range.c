/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test UUID time ranges and the saved sequence number with a controlled clock
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ex/exuuid.c"
#include <hostrt.h>

#define MILLISECOND 10000LL
#define SECOND 10000000LL
#define START 0x01DD924D00000000LL
#define RANGES_PER_SECOND 1000
#define CHECK_EQUAL(Actual, Expected) CheckEqual(__LINE__, (LONGLONG)(Actual), (LONGLONG)(Expected))

const LUID SeTcbPrivilege = { SE_TCB_PRIVILEGE, 0 };

static LONGLONG Clock;
static BOOLEAN KeyAvailable, WriteFails;
static ULONG StoredSequence = 0x123, Writes;
static VOID (*DuringWrite)(VOID);

static VOID CheckEqual(int Line, LONGLONG Actual, LONGLONG Expected)
{
    HOST_CHECK_MSG(Actual == Expected, "line %d: 0x%llx, expected 0x%llx", Line, (long long)Actual,
                   (long long)Expected);
}

static VOID SetClock(LONGLONG Time)
{
    Clock = Time;
    HostSetSystemTime((ULONG64)Time);
}

static BOOLEAN IsSequence(PUNICODE_STRING Name)
{
    return Name->Buffer[0] == L'S';
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    (void)Access; (void)Attributes;
    *Key = (HANDLE)1;
    return KeyAvailable ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI ZwCreateKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG TitleIndex,
                           PUNICODE_STRING Class, ULONG Options, PULONG Disposition)
{
    (void)Access; (void)Attributes; (void)TitleIndex; (void)Class; (void)Options; (void)Disposition;
    *Key = (HANDLE)1;
    return KeyAvailable ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
}

NTSTATUS NTAPI ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Value,
                               ULONG Length, PULONG Returned)
{
    PKEY_VALUE_PARTIAL_INFORMATION Partial = Value;

    (void)Key; (void)Class; (void)Length; (void)Returned;
    if (!IsSequence(Name))
        return STATUS_OBJECT_NAME_NOT_FOUND;
    Partial->DataLength = sizeof(StoredSequence);
    RtlCopyMemory(Partial->Data, &StoredSequence, sizeof(StoredSequence));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetValueKey(HANDLE Key, PUNICODE_STRING Name, ULONG TitleIndex, ULONG Type, PVOID Data, ULONG Length)
{
    VOID (*Callback)(VOID) = DuringWrite;
    ULONG Value;

    (void)Key; (void)TitleIndex; (void)Type;
    if (!IsSequence(Name))
        return STATUS_SUCCESS;
    HOST_CHECK(Length == sizeof(Value));
    RtlCopyMemory(&Value, Data, sizeof(Value));
    DuringWrite = NULL;
    if (Callback != NULL)
        Callback();
    Writes++;
    if (WriteFails)
        return STATUS_ACCESS_DENIED;
    StoredSequence = Value;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Key)
{
    (void)Key;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI SeSinglePrivilegeCheck(LUID Privilege, KPROCESSOR_MODE Mode)
{
    (void)Privilege; (void)Mode;
    return TRUE;
}

ULONG NTAPI RtlRandomEx(PULONG Seed)
{
    return ++*Seed & MAXLONG;
}

static LONGLONG Allocate(PULONG Sequence)
{
    ULARGE_INTEGER Time = { 0 };
    ULONG Range = 0;
    UCHAR Seed[6];

    *Sequence = 0;
    CHECK_EQUAL(NtAllocateUuids(&Time, &Range, Sequence, Seed), STATUS_SUCCESS);
    CHECK_EQUAL(Range, MILLISECOND);
    return (LONGLONG)Time.QuadPart;
}

static VOID CheckExhausted(VOID)
{
    ULARGE_INTEGER Time;
    ULONG Range, Sequence;
    UCHAR Seed[6];

    CHECK_EQUAL(NtAllocateUuids(&Time, &Range, &Sequence, Seed), STATUS_RETRY);
}

static VOID CheckRanges(LONGLONG First, ULONG Count, ULONG ExpectedSequence)
{
    ULONG Index, Sequence;

    for (Index = 0; Index < Count; Index++)
    {
        CHECK_EQUAL(Allocate(&Sequence), First + Index * MILLISECOND);
        CHECK_EQUAL(Sequence, ExpectedSequence);
    }
    CheckExhausted();
}

static VOID Restart(VOID)
{
    RtlZeroMemory(&ExpUuidCachedValues, sizeof(ExpUuidCachedValues));
    ExpUuidSequenceNumber = 0;
    ExpUuidSequenceNumberNotSaved = FALSE;
    ExpUuidInitialization();
    SetClock(START);
}

static VOID CheckSaved(ULONG Sequence)
{
    CHECK_EQUAL(ExpUuidSequenceNumber, Sequence);
    CHECK_EQUAL(StoredSequence, Sequence + EXP_UUID_SEQUENCE_LEAP);
    CHECK_EQUAL(ExpUuidSequenceNumberNotSaved, FALSE);
}

static VOID CreateAfterRollback(VOID)
{
    UUID Uuid;

    ExpUuidCachedValues.AllocatedCount = 0;
    SetClock(Clock - 3600 * SECOND);
    CHECK_EQUAL(ExUuidCreate(&Uuid), RPC_NT_UUID_LOCAL_ONLY);
}

static VOID AllocateAfterRollback(VOID)
{
    ULONG Sequence;

    SetClock(Clock - 3600 * SECOND);
    Allocate(&Sequence);
}

static VOID SetSeed(VOID)
{
    UCHAR Seed[6] = { 1, 2, 3, 4, 5, 6 };

    CHECK_EQUAL(NtSetUuidSeed(Seed), STATUS_SUCCESS);
}

static VOID TestSavedSequence(VOID)
{
    ULONG Sequence;

    KeyAvailable = TRUE;
    Restart();
    Allocate(&Sequence);
    CHECK_EQUAL(Sequence, 0x123);
    CheckSaved(0x123);

    CreateAfterRollback();
    CHECK_EQUAL(StoredSequence, 0x123 + EXP_UUID_SEQUENCE_LEAP);
    CHECK_EQUAL(ExpUuidSequenceNumberNotSaved, TRUE);
    CreateAfterRollback();
    CHECK_EQUAL(HostRunWorkItems(), 1);
    CheckSaved(0x125);
    AllocateAfterRollback();
    CheckSaved(0x126);

    DuringWrite = CreateAfterRollback;
    AllocateAfterRollback();
    CheckSaved(0x128);
    CHECK_EQUAL(HostRunWorkItems(), 0);
    DuringWrite = AllocateAfterRollback;
    AllocateAfterRollback();
    CheckSaved(0x12A);
    DuringWrite = AllocateAfterRollback;
    CreateAfterRollback();
    CHECK_EQUAL(HostRunWorkItems(), 1);
    CheckSaved(0x12C);

    Writes = 0;
    WriteFails = TRUE;
    AllocateAfterRollback();
    CHECK_EQUAL(Writes, 1);
    CHECK_EQUAL(StoredSequence, 0x12C + EXP_UUID_SEQUENCE_LEAP);
    CHECK_EQUAL(ExpUuidSequenceNumberNotSaved, TRUE);
    WriteFails = FALSE;
    Allocate(&Sequence);
    CheckSaved(0x12D);
    CHECK_EQUAL(Writes, 2);
    SetClock(Clock + SECOND);
    Allocate(&Sequence);
    CHECK_EQUAL(Writes, 2);

    StoredSequence = 0x200;
    Restart();
    SetSeed();
    Allocate(&Sequence);
    CHECK_EQUAL(Sequence, 0x200);
    CheckSaved(0x200);
    CHECK_EQUAL(ExpUuidCachedValues.NodeId[5], 6);

    StoredSequence = 0x300;
    Restart();
    DuringWrite = AllocateAfterRollback;
    Allocate(&Sequence);
    CheckSaved(0x301);
}

int main(void)
{
    ULONG Sequence, Next;
    LONGLONG Time;
    UUID Uuid = { 0 };

    ExpUuidInitialization();
    SetClock(START);
    Time = Allocate(&Sequence);
    CHECK_EQUAL(Time, START - SECOND);
    CheckRanges(START - SECOND + MILLISECOND, RANGES_PER_SECOND - 1, Sequence);
    CheckExhausted();

    SetClock(START + MILLISECOND - 1);
    CheckExhausted();
    SetClock(START + MILLISECOND);
    CheckRanges(START, 1, Sequence);

    SetClock(START + 5 * SECOND);
    CheckRanges(START + 4 * SECOND, RANGES_PER_SECOND, Sequence);

    SetClock(Clock - 1);
    CheckRanges(Clock - 2 * MILLISECOND, 2, Sequence + 1);
    SetClock(Clock - 3600 * SECOND);
    CheckRanges(Clock - 2 * MILLISECOND, 2, Sequence + 2);
    SetClock(Clock + MILLISECOND);
    CheckRanges(Clock - MILLISECOND, 1, Sequence + 2);

    SetClock(Clock + 10 * MILLISECOND);
    Time = Allocate(&Next);
    SetClock(Clock - 5 * MILLISECOND);
    CheckRanges(Time + MILLISECOND, 4, Sequence + 2);

    SetClock(Clock + MILLISECOND);
    CHECK_EQUAL(ExUuidCreate(&Uuid), RPC_NT_UUID_LOCAL_ONLY);
    Time = Clock - MILLISECOND + 0x01B21DD213814000LL;
    CHECK_EQUAL(Uuid.Data1, (ULONG)Time);
    CHECK_EQUAL(Uuid.Data2, (USHORT)(Time >> 32));
    CHECK_EQUAL(Uuid.Data3, (USHORT)((USHORT)(Time >> 48) | 0x1000));
    CheckExhausted();
    CHECK_EQUAL(HostRunWorkItems(), 1);
    TestSavedSequence();
    return HOST_CHECK_DONE();
}
