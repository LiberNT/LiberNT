/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the encoding of pointers with the process and system cookies
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static
ULONG_PTR
RotateRight(
    ULONG_PTR Value,
    ULONG Count)
{
#ifdef _WIN64
    return _rotr64(Value, Count & 63);
#else
    return _rotr(Value, Count & 31);
#endif
}

static
VOID
TestCookie(
    PVOID (NTAPI *Encode)(PVOID),
    PVOID (NTAPI *Decode)(PVOID),
    ULONG Cookie)
{
    ULONG_PTR Value, Encoded;
    ULONG Index;

    for (Index = 0; Index < sizeof(PVOID) * 8 + 2; Index++)
    {
        Value = Index < sizeof(PVOID) * 8 ? (ULONG_PTR)1 << Index : 0 - (ULONG_PTR)(Index & 1);
        Encoded = RotateRight(Value ^ Cookie, Cookie);
        ok_ptr(Encode((PVOID)Value), (PVOID)Encoded);
        ok_ptr(Decode((PVOID)Encoded), (PVOID)Value);
    }
}

START_TEST(RtlEncodePointer)
{
    ULONG Cookie = 0;

    ok_ntstatus(NtQueryInformationProcess(NtCurrentProcess(), ProcessCookie, &Cookie, sizeof(Cookie), NULL),
                STATUS_SUCCESS);
    ok(Cookie != 0, "the process has no cookie\n");

    TestCookie(RtlEncodePointer, RtlDecodePointer, Cookie);
    TestCookie(RtlEncodeSystemPointer, RtlDecodeSystemPointer, SharedUserData->Cookie);
}
