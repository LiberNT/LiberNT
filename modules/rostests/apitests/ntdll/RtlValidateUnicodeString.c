/*
 * PROJECT:     ReactOS API Tests
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Test for RtlValidateUnicodeString
 * COPYRIGHT:   Copyright 2020 Hermes Belusca-Maito
 */

#include "precomp.h"

START_TEST(RtlValidateUnicodeString)
{
    NTSTATUS Status;
    UNICODE_STRING String;
    UNICODE_STRING ValidString = RTL_CONSTANT_STRING(L"My Wild String!");

    /* Start with a valid Unicode string */
    String = ValidString;

    /* Non-zero flags are unsupported! */
    Status = RtlValidateUnicodeString(0, &String);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    Status = RtlValidateUnicodeString(1, &String);
    ok(Status == STATUS_INVALID_PARAMETER, "Status = 0x%lx\n", Status);
    Status = RtlValidateUnicodeString(0xdeadbeef, &String);
    ok(Status == STATUS_INVALID_PARAMETER, "Status = 0x%lx\n", Status);

    /* Empty string is allowed. Test also the flags. */
    RtlInitEmptyUnicodeString(&String, NULL, 0);
    Status = RtlValidateUnicodeString(0, &String);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    Status = RtlValidateUnicodeString(1, &String);
    ok(Status == STATUS_INVALID_PARAMETER, "Status = 0x%lx\n", Status);
    Status = RtlValidateUnicodeString(0xdeadbeef, &String);
    ok(Status == STATUS_INVALID_PARAMETER, "Status = 0x%lx\n", Status);

    // With a non-NULL but empty buffer, and zero lengths.
    RtlInitEmptyUnicodeString(&String, L"", 0);
    Status = RtlValidateUnicodeString(0, &String);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    Status = RtlValidateUnicodeString(1, &String);
    ok(Status == STATUS_INVALID_PARAMETER, "Status = 0x%lx\n", Status);
    Status = RtlValidateUnicodeString(0xdeadbeef, &String);
    ok(Status == STATUS_INVALID_PARAMETER, "Status = 0x%lx\n", Status);

    // With a non-NULL but empty buffer, and zero Length, non-zero MaximumLength.
    RtlInitEmptyUnicodeString(&String, L"", sizeof(WCHAR));
    String.Length = 0;
    Status = RtlValidateUnicodeString(0, &String);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    Status = RtlValidateUnicodeString(1, &String);
    ok(Status == STATUS_INVALID_PARAMETER, "Status = 0x%lx\n", Status);
    Status = RtlValidateUnicodeString(0xdeadbeef, &String);
    ok(Status == STATUS_INVALID_PARAMETER, "Status = 0x%lx\n", Status);

    /* NULL pointer is also allowed! Test also the flags. */
    Status = RtlValidateUnicodeString(0, NULL);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    Status = RtlValidateUnicodeString(1, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "Status = 0x%lx\n", Status);
    Status = RtlValidateUnicodeString(0xdeadbeef, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "Status = 0x%lx\n", Status);


    /*
     * Now test invalid strings.
     */

    // NULL buffer but non-zero lengths.
    String = ValidString;
    String.Buffer = NULL;
    Status = RtlValidateUnicodeString(0, &String);
    ok(Status == STATUS_INVALID_PARAMETER, "Status = 0x%lx\n", Status);

    // NULL buffer, zero Length, non-zero MaximumLength.
    String = ValidString;
    String.Buffer = NULL;
    String.Length = 0;
    Status = RtlValidateUnicodeString(0, &String);
    ok(Status == STATUS_INVALID_PARAMETER, "Status = 0x%lx\n", Status);

    // NULL buffer, non-zero Length, zero MaximumLength
    // (tests also the case Length > MaximumLength that must fail).
    String = ValidString;
    String.Buffer = NULL;
    String.MaximumLength = 0;
    Status = RtlValidateUnicodeString(0, &String);
    ok(Status == STATUS_INVALID_PARAMETER, "Status = 0x%lx\n", Status);

    // Non-NULL buffer, non-zero Length, zero MaximumLength.
    String = ValidString;
    String.MaximumLength = 0;
    Status = RtlValidateUnicodeString(0, &String);
    ok(Status == STATUS_INVALID_PARAMETER, "Status = 0x%lx\n", Status);

    /* Non-NULL buffer, odd lengths */

    String = ValidString;
    String.Length--; // Length was already >= 2 so it remains > 0.
    Status = RtlValidateUnicodeString(0, &String);
    ok(Status == STATUS_INVALID_PARAMETER, "Status = 0x%lx\n", Status);

    String.MaximumLength--; // MaximumLength was already >= 2 so it remains > 0.
    Status = RtlValidateUnicodeString(0, &String);
    ok(Status == STATUS_INVALID_PARAMETER, "Status = 0x%lx\n", Status);
}

START_TEST(RtlGUIDFromString)
{
    static const struct
    {
        const WCHAR *Text;
        GUID Guid;
    } Cases[] =
    {
        {L"{00000000-0000-0000-0000-000000000000}", {0}},
        {L"{00112233-4455-6677-8899-aAbBcCdDeEfF}",
            {0x00112233, 0x4455, 0x6677, {0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff}}},
        {L"{ffffffff-ffff-ffff-ffff-ffffffffffff}",
            {0xffffffff, 0xffff, 0xffff, {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff}}},
    };

    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        UNICODE_STRING String;
        GUID Guid = {0};
        NTSTATUS Status;

        RtlInitUnicodeString(&String, Cases[Index].Text);
        Status = RtlGUIDFromString(&String, &Guid);
        ok(Status == STATUS_SUCCESS && IsEqualGUID(&Guid, &Cases[Index].Guid),
           "Case %u: status %#lx, first GUID field %#lx\n", Index, (ULONG)Status, Guid.Data1);
    }
}

START_TEST(RtlStringFromGUID)
{
    static const struct
    {
        GUID Guid;
        const WCHAR *Text;
    } Cases[] =
    {
        {{0}, L"{00000000-0000-0000-0000-000000000000}"},
        {{0x00112233, 0x4455, 0x6677, {0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff}},
            L"{00112233-4455-6677-8899-AABBCCDDEEFF}"},
        {{0xffffffff, 0xffff, 0xffff, {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff}},
            L"{FFFFFFFF-FFFF-FFFF-FFFF-FFFFFFFFFFFF}"},
    };

    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        UNICODE_STRING Actual = {0};
        UNICODE_STRING Expected;
        NTSTATUS Status;

        RtlInitUnicodeString(&Expected, Cases[Index].Text);
        Status = RtlStringFromGUID(&Cases[Index].Guid, &Actual);
        ok(Status == STATUS_SUCCESS, "Case %u: status %#lx\n", Index, (ULONG)Status);
        if (Status != STATUS_SUCCESS)
            continue;

        ok(Actual.Buffer && Actual.Length == Expected.Length &&
           Actual.MaximumLength >= Actual.Length + sizeof(WCHAR) &&
           Actual.Buffer[Actual.Length / sizeof(WCHAR)] == 0,
           "Case %u: length %u, maximum length %u\n",
           Index, (UINT)Actual.Length, (UINT)Actual.MaximumLength);
        ok(Actual.Buffer && Actual.Length == Expected.Length &&
           Actual.MaximumLength >= Actual.Length && RtlEqualUnicodeString(&Actual, &Expected, TRUE),
           "Case %u: unexpected string contents\n", Index);
        RtlFreeUnicodeString(&Actual);
    }
}

START_TEST(RtlGuidStringRoundTrip)
{
    static const GUID Guids[] =
    {
        {1, 2, 3, {0, 4, 0, 5, 0, 6, 0, 7}},
        {0xa000000b, 0xc00d, 0xe00f, {0x80, 0, 0xad, 0, 0xbe, 0, 0xef, 0}},
        {0x10203040, 0x5060, 0x7080, {0x90, 0xa0, 0xb0, 0xc0, 0xd0, 0xe0, 0xf0, 0}},
        {0x01000000, 0x0001, 0x0100, {1, 0, 0, 0, 0, 0, 0, 1}},
    };

    for (UINT Index = 0; Index < ARRAYSIZE(Guids); ++Index)
    {
        UNICODE_STRING Text = {0};
        GUID Parsed = {0};
        NTSTATUS Status;

        Status = RtlStringFromGUID(&Guids[Index], &Text);
        ok(Status == STATUS_SUCCESS && Text.Buffer != NULL,
           "Case %u: formatting returned %#lx\n", Index, (ULONG)Status);
        if (Status != STATUS_SUCCESS || !Text.Buffer)
            continue;

        Status = RtlGUIDFromString(&Text, &Parsed);
        ok(Status == STATUS_SUCCESS && IsEqualGUID(&Parsed, &Guids[Index]),
           "Case %u: parsing returned %#lx, first GUID field %#lx\n", Index, (ULONG)Status, Parsed.Data1);
        RtlFreeUnicodeString(&Text);
    }
}
