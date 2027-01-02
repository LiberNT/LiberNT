/*
 * PROJECT:     LiberNT Kernel-Mode Test Suite
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a new entropy source reseeds the system random number generator
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <kmt_test.h>
#include <ksecdd/entropy.h>

static
ULONGLONG
SeedVersion(VOID)
{
    return *(volatile ULONGLONG *)&SharedUserData->RNGSeedVersion;
}

START_TEST(KsecEntropySource)
{
    ENTROPY_SOURCE_HANDLE Source;
    ULONGLONG Before, After;
    UCHAR Data[64];
    NTSTATUS Status;
    ULONG Type;

    RtlFillMemory(Data, sizeof(Data), 0xA5);
    ok(SeedVersion() != 0, "the seed version is 0\n");

    for (Type = 0; Type <= 8; Type++)
    {
        Source = NULL;
        Status = EntropyRegisterSource(&Source, (ENTROPY_SOURCE_TYPE)Type, L"LiberNT kmtest");
        trace("type %lu: status 0x%08lx, source %p\n", Type, Status, Source);
        ok_eq_hex(Status, Type >= 1 && Type <= 3 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER);
        if (!NT_SUCCESS(Status))
            continue;

        Before = SeedVersion();
        Status = EntropyProvideData(Source, Data, sizeof(Data), sizeof(Data) * 8 * 1000);
        After = SeedVersion();
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok(After > Before, "the first data left the seed version at %I64u\n", After);

        Before = SeedVersion();
        Status = EntropyProvideData(Source, Data, sizeof(Data), sizeof(Data) * 8 * 1000);
        After = SeedVersion();
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok(After == Before, "later data moved the seed version from %I64u to %I64u\n", Before, After);

        Status = EntropyUnregisterSource(Source);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
}
