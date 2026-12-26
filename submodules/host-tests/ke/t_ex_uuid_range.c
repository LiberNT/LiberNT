/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how UUID time ranges run out and recover with a controlled clock
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ex/exuuid.c"
#include <hostrt.h>

#define MILLISECOND 10000LL
#define SECOND 10000000LL
#define START 0x01DD924D00000000LL
#define RANGES_PER_SECOND 1000
#define CHECK_EQUAL(Actual, Expected) CheckEqual(__LINE__, (LONGLONG)(Actual), (LONGLONG)(Expected))

static LONGLONG Clock;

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

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    (void)Key; (void)Access; (void)Attributes;
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI ZwCreateKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG TitleIndex,
                           PUNICODE_STRING Class, ULONG Options, PULONG Disposition)
{
    (void)Key; (void)Access; (void)Attributes; (void)TitleIndex; (void)Class; (void)Options; (void)Disposition;
    return STATUS_ACCESS_DENIED;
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
    return HOST_CHECK_DONE();
}
