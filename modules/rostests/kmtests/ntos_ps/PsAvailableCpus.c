/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test available CPU queries, change notifications and multiple group affinity tokens
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static LONG CallbackCount;

static
VOID
NTAPI
TestCpusChanged(
    _In_ PVOID Parameter)
{
    ok(Parameter == (PVOID)0x55, "parameter %p\n", Parameter);
    InterlockedIncrement(&CallbackCount);
}

START_TEST(PsAvailableCpus)
{
    struct
    {
        KAFFINITY_EX Affinity;
        KAFFINITY Extra[32];
    } Buffer;
    PKAFFINITY_EX Affinity = &Buffer.Affinity;
    ULONG Count = 0, ProcessCount = 0, Bits = 0;
    ULONG64 Sequence = 0, ProcessSequence = 0, Stale = 0;
    PS_AVAILABLE_CPUS_CHANGE_REGISTRATION Registration = NULL;
    PAFFINITY_TOKEN Token = NULL;
    GROUP_AFFINITY Group;
    USHORT Index;

    ok_eq_hex(PsQuerySystemAvailableCpusCount(&Count, &Sequence), STATUS_SUCCESS);
    ok_eq_ulong(Count, KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS));
    ok(Sequence != 0, "sequence 0\n");
    ok_eq_hex(PsQueryProcessAvailableCpusCount(PsGetCurrentProcess(), &ProcessCount, &ProcessSequence), STATUS_SUCCESS);
    ok_eq_ulong(ProcessCount, Count);

    RtlZeroMemory(&Buffer, sizeof(Buffer));
    Affinity->Size = 0;
    ok_eq_hex(PsQuerySystemAvailableCpus(Affinity, NULL, &Sequence), STATUS_BUFFER_TOO_SMALL);
    Affinity->Size = (USHORT)(1 + RTL_NUMBER_OF(Buffer.Extra));
    ok_eq_hex(PsQuerySystemAvailableCpus(Affinity, NULL, &Sequence), STATUS_SUCCESS);
    for (Index = 0; Index < Affinity->Count; Index++)
        Bits += RtlNumberOfSetBitsUlongPtr(Affinity->Bitmap[Index]);
    ok_eq_ulong(Bits, Count);
    ok_eq_hex(PsQueryProcessAvailableCpus(PsGetCurrentProcess(), Affinity, &Sequence, &ProcessSequence), STATUS_SUCCESS);
    trace("system sequence %I64u, process sequence %I64u\n", Sequence, ProcessSequence);

    CallbackCount = 0;
    ok_eq_hex(PsRegisterSystemAvailableCpusChangeNotification(TestCpusChanged, (PVOID)0x55, &Sequence, &Registration),
              STATUS_SUCCESS);
    ok_eq_long(CallbackCount, 0L);
    PsUnregisterAvailableCpusChangeNotification(Registration);
    ok_eq_hex(PsRegisterProcessAvailableCpusChangeNotification(PsGetCurrentProcess(), TestCpusChanged, (PVOID)0x55,
                                                               &Stale, &Registration), STATUS_SUCCESS);
    trace("callbacks after registering with a stale sequence: %ld\n", CallbackCount);
    PsUnregisterAvailableCpusChangeNotification(Registration);

    ok_eq_hex(PsAllocateAffinityToken(&Token), STATUS_SUCCESS);
    if (Token == NULL) return;

    RtlZeroMemory(&Group, sizeof(Group));
    Group.Group = 0;
    Group.Mask = 1;
    ok_eq_hex(PsSetSystemMultipleGroupAffinityThread(&Group, 1, Token), STATUS_SUCCESS);
    ok_eq_ulong(KeGetCurrentProcessorNumberEx(NULL), 0UL);
    PsRevertToUserMultipleGroupAffinityThread(Token);
    PsRevertToUserMultipleGroupAffinityThread(Token);
    PsFreeAffinityToken(Token);
}
