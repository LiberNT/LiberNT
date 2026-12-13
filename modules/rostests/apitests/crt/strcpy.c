/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for strcpy
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#include <stdio.h>
#include <string.h>

typedef char *(__cdecl *PFN_STRCPY)(char *, const char *);

static PFN_STRCPY volatile pstrcpy = strcpy;

START_TEST(strcpy)
{
    static const char Source[] = { 'a', 'b', 'c', 0, 'x', 'y', 0 };
    char Buffer[16];
    char *Result;
    unsigned int i;

    memset(Buffer, 0x55, sizeof(Buffer));
    Result = pstrcpy(Buffer, Source);
    ok(Result == Buffer, "strcpy returned %p, expected %p\n", Result, Buffer);
    ok(memcmp(Buffer, "abc", 4) == 0, "Wrong copy %.4s\n", Buffer);
    for (i = 4; i < sizeof(Buffer); i++)
        ok(Buffer[i] == 0x55, "Byte %u past the terminator changed to 0x%x\n", i, (unsigned char)Buffer[i]);

    memset(Buffer, 0x55, sizeof(Buffer));
    Result = pstrcpy(Buffer, "");
    ok(Result == Buffer, "strcpy returned %p, expected %p\n", Result, Buffer);
    ok(Buffer[0] == 0, "Empty copy wrote 0x%x\n", (unsigned char)Buffer[0]);
    ok(Buffer[1] == 0x55, "Empty copy wrote past the terminator: 0x%x\n", (unsigned char)Buffer[1]);

    memset(Buffer, 0x55, sizeof(Buffer));
    Result = pstrcpy(Buffer + 1, "\xff\x80z");
    ok(Result == Buffer + 1, "strcpy returned %p, expected %p\n", Result, Buffer + 1);
    ok(Buffer[0] == 0x55, "Byte before the destination changed to 0x%x\n", (unsigned char)Buffer[0]);
    ok(memcmp(Buffer + 1, "\xff\x80z", 4) == 0, "High bytes were not copied as they are\n");
    ok(Buffer[5] == 0x55, "Byte past the terminator changed to 0x%x\n", (unsigned char)Buffer[5]);
}
