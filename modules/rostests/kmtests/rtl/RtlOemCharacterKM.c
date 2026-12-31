/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for characters of the OEM code page in short file names
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

NTSYSAPI BOOLEAN NTAPI RtlIsValidOemCharacter(PWCHAR Char);
NTSYSAPI NTSTATUS NTAPI RtlUnicodeToOemN(PCHAR, ULONG, PULONG, PCWCH, ULONG);
NTSYSAPI NTSTATUS NTAPI RtlUpcaseUnicodeToOemN(PCHAR, ULONG, PULONG, PCWCH, ULONG);

START_TEST(RtlOemCharacterKM)
{
    static const struct
    {
        WCHAR Character;
        BOOLEAN Valid;
        WCHAR Result;
    } Tests[] =
    {
        { L'a', TRUE, L'A' }, { L'A', TRUE, L'A' }, { L'~', TRUE, L'~' }, { L'?', FALSE, L'?' },
        { 0xe9, TRUE, 0xc9 }, { 0xe0, TRUE, 0xc0 }, { 0xa6, TRUE, 0x258c }, { 0xa9, TRUE, L'C' },
        { 0x2007, TRUE, 0xa0 }, { 0x2012, TRUE, L'-' }, { 0x2026, TRUE, L'.' }, { 0x3042, FALSE, 0x3042 },
    };
    static const WCHAR Text[] = { 0xe9, 0x20ac, L'z' };
    CHAR Bytes[4];
    NTSTATUS Status;
    ULONG Written;
    ULONG i;

    RtlFillMemory(Bytes, sizeof(Bytes), 0x33);
    Status = RtlUpcaseUnicodeToOemN(Bytes, sizeof(Bytes), &Written, Text, sizeof(Text[0]));
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Written != 1 || (UCHAR)Bytes[0] != 0x90)
    {
        skip(FALSE, "The OEM code page is not 437\n");
        return;
    }

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        WCHAR Character = Tests[i].Character;
        BOOLEAN Valid = RtlIsValidOemCharacter(&Character);

        ok(Valid == Tests[i].Valid, "0x%x: %u\n", Tests[i].Character, Valid);
        ok(Character == Tests[i].Result, "0x%x: 0x%x, expected 0x%x\n", Tests[i].Character, Character, Tests[i].Result);
    }

    Status = RtlUnicodeToOemN(Bytes, sizeof(Bytes), &Written, Text, sizeof(Text));
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Written, 3);
    ok_eq_hex((UCHAR)Bytes[0], 0xe9);
    ok_eq_hex((UCHAR)Bytes[1], 0x80);

    Status = RtlUpcaseUnicodeToOemN(Bytes, 2, &Written, Text, sizeof(Text));
    ok_eq_hex(Status, STATUS_BUFFER_OVERFLOW);
    ok_eq_ulong(Written, 2);

    ok_eq_hex((UCHAR)RtlUpperChar('z'), 'Z');
    ok_eq_hex((UCHAR)RtlUpperChar('\xe0'), 0xe0);
    ok_eq_hex(RtlUpcaseUnicodeChar(0x10d0), 0x10d0);
    ok_eq_hex(RtlUpcaseUnicodeChar(0x3b1), 0x391);
}
