/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test RtlFindClosestEncodableLength and RtlQueryElevationFlags
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef NTSTATUS (NTAPI *PFINDLENGTH)(ULONGLONG, PULONGLONG);
typedef NTSTATUS (NTAPI *PQUERYELEVATION)(PULONG);

static void
CheckLength(PFINDLENGTH Find, ULONGLONG Source, NTSTATUS ExpectedStatus, ULONGLONG Expected)
{
    ULONGLONG Target = 0xdeadbeefdeadbeefULL;
    NTSTATUS Status = Find(Source, &Target);

    ok(Status == ExpectedStatus, "%#I64x: status %#lx\n", Source, Status);
    if (NT_SUCCESS(Status) && NT_SUCCESS(ExpectedStatus))
        ok(Target == Expected, "%#I64x: target %#I64x, expected %#I64x\n", Source, Target, Expected);
}

START_TEST(RtlEncodableLength)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    PFINDLENGTH Find = (PFINDLENGTH)GetProcAddress(Ntdll, "RtlFindClosestEncodableLength");
    PQUERYELEVATION Query = (PQUERYELEVATION)GetProcAddress(Ntdll, "RtlQueryElevationFlags");
    ULONG Flags = 0xdeadbeef, Expected;

    ok(Find != NULL, "RtlFindClosestEncodableLength is not exported\n");
    if (Find)
    {
        CheckLength(Find, 0, STATUS_SUCCESS, 0);
        CheckLength(Find, 0x1234, STATUS_SUCCESS, 0x1234);
        CheckLength(Find, 0xFFFFFFFF, STATUS_SUCCESS, 0xFFFFFFFF);
        CheckLength(Find, 0x100000000ULL, STATUS_SUCCESS, 0x100000000ULL);
        CheckLength(Find, 0x100000001ULL, STATUS_SUCCESS, 0x100000100ULL);
        CheckLength(Find, 0xFFFFFFFF00ULL, STATUS_SUCCESS, 0xFFFFFFFF00ULL);
        CheckLength(Find, 0xFFFFFFFF01ULL, STATUS_SUCCESS, 0x10000000000ULL);
        CheckLength(Find, 0x10000000001ULL, STATUS_SUCCESS, 0x10000010000ULL);
        CheckLength(Find, 0xFFFFFFFF0000ULL, STATUS_SUCCESS, 0xFFFFFFFF0000ULL);
        CheckLength(Find, 0xFFFFFFFF0001ULL, STATUS_SUCCESS, 0x1000000000000ULL);
        CheckLength(Find, 0xFFFFFFFF00000000ULL, STATUS_SUCCESS, 0xFFFFFFFF00000000ULL);
        CheckLength(Find, 0xFFFFFFFF00000001ULL, STATUS_UNSUCCESSFUL, 0);
    }

    ok(Query != NULL, "RtlQueryElevationFlags is not exported\n");
    if (Query)
    {
        ok(Query(&Flags) == STATUS_SUCCESS, "RtlQueryElevationFlags failed\n");
        Expected = ((SharedUserData->SharedDataFlags >> 1) & 7);
        ok((Flags & 7) == Expected, "flags %#lx, shared data flags %#lx\n", Flags, SharedUserData->SharedDataFlags);
        ok((Flags & ~0xfUL) == 0, "reserved flags %#lx\n", Flags);
        trace("elevation flags %#lx\n", Flags);
    }
}
