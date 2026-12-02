/*
 * PROJECT:         ReactOS API tests
 * LICENSE:         LGPLv2.1+ - See COPYING.LIB in the top level directory
 * PURPOSE:         Test for RtlUnicodeStringToAnsiString
 * PROGRAMMERS:     Pierre Schweitzer <pierre@reactos.org>
 */

#include "precomp.h"

START_TEST(RtlUnicodeStringToAnsiString)
{
    WCHAR BufferU[10];
    CHAR BufferA[10];
    UNICODE_STRING StringU;
    ANSI_STRING StringA;
    NTSTATUS Status;
    DWORD i;

    memset(BufferU, 0xAA, sizeof(BufferU));
    memset(BufferA, 0xAA, sizeof(BufferA));

    BufferU[0] = L'A';
    BufferU[1] = UNICODE_NULL;

    StringU.Buffer = BufferU;
    StringU.MaximumLength = 10 * sizeof(WCHAR);

    RtlInitUnicodeString(&StringU, BufferU);
    ok(StringU.Length == 1 * sizeof(WCHAR), "Invalid size: %d\n", StringU.Length);
    ok(StringU.MaximumLength == 2 * sizeof(WCHAR), "Invalid size: %d\n", StringU.MaximumLength);
    ok(StringU.Buffer == BufferU, "Invalid buffer: %p\n", StringU.Buffer);

    StringA.Buffer = BufferA;
    StringA.MaximumLength = 10 * sizeof(CHAR);

    Status = RtlUnicodeStringToAnsiString(&StringA, &StringU, FALSE);
    ok(NT_SUCCESS(Status), "RtlUnicodeStringToAnsiString failed: %lx\n", Status);
    ok(StringA.Length == 1 * sizeof(CHAR), "Invalid size: %d\n", StringA.Length);
    ok(StringA.MaximumLength == 10 * sizeof(CHAR), "Invalid size: %d\n", StringA.MaximumLength);
    ok(StringA.Buffer == BufferA, "Invalid buffer: %p\n", StringA.Buffer);

    for (i = 0; i < 10; ++i)
    {
        if (BufferA[i] == 0)
        {
            break;
        }
    }

    ok(i != 10, "String was not null terminated!\n");
}

START_TEST(CountedUnicodeCompare)
{
    static WCHAR Lower[] = {L'a', 0, L'b', 0};
    static WCHAR Upper[] = {L'A', 0, L'B', 0};
    static WCHAR Different[] = {L'a', 0, L'c', 0};
    static const struct
    {
        WCHAR *First;
        WCHAR *Second;
        USHORT FirstChars;
        USHORT SecondChars;
        BOOLEAN IgnoreCase;
        LONG Sign;
    } Cases[] =
    {
        {Lower, Upper, 0, 0, FALSE, 0},
        {Lower, Upper, 3, 3, TRUE, 0},
        {Lower, Upper, 3, 3, FALSE, 1},
        {Lower, Different, 3, 3, TRUE, -1},
        {Lower, Different, 2, 3, TRUE, -1},
    };

    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        UNICODE_STRING First, Second;
        LONG Result;
        BOOLEAN Equal;

        First.Buffer = Cases[Index].First;
        First.Length = Cases[Index].FirstChars * sizeof(WCHAR);
        First.MaximumLength = sizeof(Lower);
        Second.Buffer = Cases[Index].Second;
        Second.Length = Cases[Index].SecondChars * sizeof(WCHAR);
        Second.MaximumLength = sizeof(Lower);

        Result = RtlCompareUnicodeStrings(First.Buffer, Cases[Index].FirstChars,
                                          Second.Buffer, Cases[Index].SecondChars, Cases[Index].IgnoreCase);
        ok((Result > 0) - (Result < 0) == Cases[Index].Sign,
           "Case %u: array comparison returned %ld, expected sign %ld\n", Index, Result, Cases[Index].Sign);

        Result = RtlCompareUnicodeString(&First, &Second, Cases[Index].IgnoreCase);
        ok((Result > 0) - (Result < 0) == Cases[Index].Sign,
           "Case %u: string comparison returned %ld, expected sign %ld\n", Index, Result, Cases[Index].Sign);

        Equal = RtlEqualUnicodeString(&First, &Second, Cases[Index].IgnoreCase);
        ok(Equal == (Cases[Index].Sign == 0), "Case %u: equality returned %u\n", Index, (UINT)Equal);
    }
}

START_TEST(RtlHashUnicodeString)
{
    static WCHAR Lower[] = {L'a', 0, L'b', 0};
    static WCHAR Upper[] = {L'A', 0, L'B', 0};
    static WCHAR Different[] = {L'a', 0, L'c', 0};
    static const struct
    {
        WCHAR *Text;
        USHORT Chars;
        BOOLEAN IgnoreCase;
        ULONG Hash;
    } Cases[] =
    {
        {Lower, 3, FALSE, 0x2fc3e043},
        {Lower, 3, TRUE, 0x2001f003},
        {Upper, 3, TRUE, 0x2001f003},
        {Different, 3, FALSE, 0x2fc3e044},
        {Lower, 1, FALSE, 0x61},
    };

    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        UNICODE_STRING String;
        ULONG Hash = 0;
        NTSTATUS Status;

        String.Buffer = Cases[Index].Text;
        String.Length = (USHORT)(Cases[Index].Chars * sizeof(WCHAR));
        String.MaximumLength = sizeof(Lower);
        Status = RtlHashUnicodeString(&String, Cases[Index].IgnoreCase,
                                      HASH_STRING_ALGORITHM_X65599, &Hash);
        ok(Status == STATUS_SUCCESS && Hash == Cases[Index].Hash,
           "Case %u: status %#lx and hash %#lx, expected %#lx\n",
           Index, (ULONG)Status, Hash, Cases[Index].Hash);
    }
}

START_TEST(RtlCopyString)
{
    static const struct
    {
        USHORT Capacity;
        USHORT CopiedChars;
        BOOLEAN HasSource;
    } Cases[] =
    {
        {4, 0, FALSE},
        {2, 2, TRUE},
        {3, 3, TRUE},
        {4, 3, TRUE},
    };
    CHAR Text[] = {'a', 0, 'b', 0};
    STRING Source = {3 * sizeof(CHAR), sizeof(Text), Text};

    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        CHAR Buffer[] = {'Z', 'Z', 'Z', 'Z', 'Z', 'Z'};
        USHORT Capacity = (USHORT)(Cases[Index].Capacity * sizeof(CHAR));
        USHORT CopiedBytes = (USHORT)(Cases[Index].CopiedChars * sizeof(CHAR));
        STRING Destination = {sizeof(CHAR), Capacity, Buffer};

        RtlCopyString(&Destination, Cases[Index].HasSource ? &Source : NULL);
        ok(Destination.Buffer == Buffer && Destination.MaximumLength == Capacity &&
           Destination.Length == CopiedBytes && !memcmp(Buffer, Text, CopiedBytes) &&
           Buffer[Cases[Index].Capacity] == 'Z',
           "Case %u: length %u, capacity %u, expected %u and %u\n",
           Index, (UINT)Destination.Length, (UINT)Destination.MaximumLength,
           (UINT)CopiedBytes, (UINT)Capacity);
    }
}

START_TEST(RtlCopyUnicodeString)
{
    static const struct
    {
        USHORT Capacity;
        USHORT CopiedChars;
        BOOLEAN HasSource;
    } Cases[] =
    {
        {4, 0, FALSE},
        {2, 2, TRUE},
        {3, 3, TRUE},
        {4, 3, TRUE},
    };
    WCHAR Text[] = {L'a', 0, L'b', 0};
    UNICODE_STRING Source = {3 * sizeof(WCHAR), sizeof(Text), Text};

    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        WCHAR Buffer[] = {0x55aa, 0x55aa, 0x55aa, 0x55aa, 0x55aa, 0x55aa};
        USHORT Capacity = (USHORT)(Cases[Index].Capacity * sizeof(WCHAR));
        USHORT CopiedBytes = (USHORT)(Cases[Index].CopiedChars * sizeof(WCHAR));
        UNICODE_STRING Destination = {sizeof(WCHAR), Capacity, Buffer};

        RtlCopyUnicodeString(&Destination, Cases[Index].HasSource ? &Source : NULL);
        ok(Destination.Buffer == Buffer && Destination.MaximumLength == Capacity &&
           Destination.Length == CopiedBytes && !memcmp(Buffer, Text, CopiedBytes) &&
           Buffer[Cases[Index].Capacity] == 0x55aa,
           "Case %u: length %u, capacity %u, expected %u and %u\n",
           Index, (UINT)Destination.Length, (UINT)Destination.MaximumLength,
           (UINT)CopiedBytes, (UINT)Capacity);
    }
}
