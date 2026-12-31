/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Escape filter elements into a buffer of the exact size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winldap.h>

START_TEST(EscapeFilter)
{
    static char Source[] = "a*(b)\\c\0z";
    char Text[64];
    ULONG Size, Index;

    Size = ldap_escape_filter_elementA(Source, sizeof(Source) - 1, NULL, 0);
    ok(Size > 0 && Size < sizeof(Text) - 8, "Size %lu\n", Size);
    FillMemory(Text, sizeof(Text), 0xcc);
    ok(ldap_escape_filter_elementA(Source, sizeof(Source) - 1, Text, Size) == LDAP_SUCCESS, "The call failed\n");
    ok(Text[Size - 1] == 0, "Character %lu is 0x%02x\n", Size - 1, (BYTE)Text[Size - 1]);
    for (Index = Size; Index < sizeof(Text) && Text[Index] == (char)0xcc; Index++)
        ;
    ok(Index == sizeof(Text), "Byte %lu after a buffer of %lu bytes was written\n", Index, Size);
    ok(strlen(Text) == Size - 1, "Text '%s' for a size of %lu\n", Text, Size);
}
