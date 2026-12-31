/*
 * PROJECT:         ReactOS API tests
 * LICENSE:         LGPLv2.1+ - See COPYING.LIB in the top level directory
 * PURPOSE:         Test for RtlIsNameLegalDOS8Dot3
 * PROGRAMMER:      Thomas Faber <thomas.faber@reactos.org>
 */

#include "precomp.h"
#include <winnls.h>

static void TestCountedNames(void)
{
    static const struct
    {
        PCWSTR Name;
        PCSTR Oem;
        BOOLEAN Legal;
        BOOLEAN Spaces;
    } Cases[] =
    {
        {L"", "", TRUE, FALSE},
        {L".", ".", TRUE, FALSE},
        {L"..", "..", TRUE, FALSE},
        {L".abc", ".ABC", FALSE, FALSE},
        {L"abc.", "ABC.", FALSE, FALSE},
        {L" abc", " ABC", TRUE, TRUE},
        {L"a. b", "A. B", TRUE, TRUE},
        {L"a .b", "A .B", FALSE, FALSE},
        {L"ab ", "AB ", FALSE, FALSE},
        {L"a+b", "A+B", FALSE, FALSE},
        {L"a.b.c", "A.B.C", FALSE, FALSE},
        {L"abcdefgh.xyz", "ABCDEFGH.XYZ", TRUE, FALSE},
        {L"abcdefghi", "ABCDEFGHI", FALSE, FALSE},
        {L"abc.wxyz", "ABC.WXYZ", FALSE, FALSE},
        {L"abcdefghi.xyz", "", FALSE, FALSE},
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        CHAR Data[16];
        OEM_STRING Oem = {0, sizeof(Data), Data};
        UNICODE_STRING Name;
        BOOLEAN Spaces = 0x55;
        BOOLEAN Legal;
        SIZE_T Bytes = strlen(Cases[i].Oem);

        RtlInitUnicodeString(&Name, Cases[i].Name);
        memset(Data, 0x55, sizeof(Data));
        Legal = RtlIsNameLegalDOS8Dot3(&Name, &Oem, &Spaces);
        ok(Legal == Cases[i].Legal, "%lu: legal %u\n", i, Legal);
        ok(Spaces == (Legal ? Cases[i].Spaces : 0x55), "%lu: spaces %u\n", i, Spaces);
        ok(Oem.Length == Bytes, "%lu: length %u\n", i, Oem.Length);
        ok(!memcmp(Data, Cases[i].Oem, Bytes), "%lu: wrong OEM bytes\n", i);
        ok(Data[Bytes] == 0x55, "%lu: wrote past the counted name\n", i);
        Legal = RtlIsNameLegalDOS8Dot3(&Name, NULL, NULL);
        ok(Legal == Cases[i].Legal, "%lu: legal without outputs %u\n", i, Legal);
    }
}

static void TestOutputCapacity(void)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"foo.bar");
    CHAR Buffer[8];
    USHORT Capacity;

    for (Capacity = 0; Capacity <= sizeof(Buffer); ++Capacity)
    {
        OEM_STRING Oem = {0, Capacity, Buffer};
        BOOLEAN Spaces = 0x55;
        BOOLEAN Legal;

        memset(Buffer, '#', sizeof(Buffer));
        Legal = RtlIsNameLegalDOS8Dot3(&Name, &Oem, &Spaces);
        ok(Legal == (Capacity >= 7), "Capacity %u: legal %u\n", Capacity, Legal);
        ok(Oem.Length == (Capacity >= 7 ? 7 : 0), "Capacity %u: length %u\n", Capacity, Oem.Length);
        ok(Spaces == (Capacity >= 7 ? FALSE : 0x55), "Capacity %u: spaces %u\n", Capacity, Spaces);
        ok(!memcmp(Buffer, Capacity >= 7 ? "FOO.BAR#" : "########", sizeof(Buffer)),
           "Capacity %u: wrong buffer contents\n", Capacity);
    }
}

START_TEST(RtlIsNameLegalDOS8Dot3)
{
    UNICODE_STRING Name;
    CHAR OemNameBuffer[13];
    OEM_STRING OemName;
    BOOLEAN NameContainsSpaces;
    BOOLEAN IsLegal;

    RtlInitUnicodeString(&Name, L"\x00ae");
    RtlFillMemory(OemNameBuffer, sizeof(OemNameBuffer), 0x55);
    OemName.Buffer = OemNameBuffer;
    OemName.Length = 0;
    OemName.MaximumLength = sizeof(OemNameBuffer);
    NameContainsSpaces = 0x55;
    IsLegal = RtlIsNameLegalDOS8Dot3(&Name, &OemName, &NameContainsSpaces);
    ok(IsLegal == TRUE, "IsLegal = %u\n", IsLegal);
    ok(NameContainsSpaces == FALSE, "NameContainsSpaces = %u\n", NameContainsSpaces);
    ok(OemName.Length == 1, "OemName.Length = %u\n", OemName.Length);
    ok(OemNameBuffer[0] == 'R', "OemNameBuffer[0] = 0x%x\n", OemNameBuffer[0]);
    ok(OemNameBuffer[1] == 0x55, "OemNameBuffer[1] = 0x%x\n", OemNameBuffer[1]);
    ok(OemNameBuffer[2] == 0x55, "OemNameBuffer[2] = 0x%x\n", OemNameBuffer[2]);

    if (GetOEMCP() == 437)
    {
        /* A best-fit control byte and an unmappable character both leave a
         * complete OEM spelling, even though neither spelling is legal. */
        RtlInitUnicodeString(&Name, L"a\u00a4b");
        NameContainsSpaces = 0x55;
        IsLegal = RtlIsNameLegalDOS8Dot3(&Name, &OemName, &NameContainsSpaces);
        ok(!IsLegal, "Accepted a control byte\n");
        ok(OemName.Length == 3 && !memcmp(OemName.Buffer, "A\x0f" "B", 3), "Wrong OEM control byte\n");
        ok(NameContainsSpaces == 0x55, "Modified spaces on failure\n");

        RtlInitUnicodeString(&Name, L"a\u30c7b");
        IsLegal = RtlIsNameLegalDOS8Dot3(&Name, &OemName, &NameContainsSpaces);
        ok(!IsLegal, "Accepted a substitution character\n");
        ok(OemName.Length == 3 && !memcmp(OemName.Buffer, "A?B", 3), "Missing OEM substitution\n");
        ok(NameContainsSpaces == 0x55, "Modified spaces on failure\n");
    }

    TestCountedNames();
    TestOutputCapacity();
}
