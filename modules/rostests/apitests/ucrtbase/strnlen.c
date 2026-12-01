/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover bounded narrow string lengths
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>

START_TEST(strnlen)
{
    static const char Unterminated[] = {'a', 'b', 'c'};
    static const char Embedded[] = {'a', '\0', 'b'};
    static const char Bytes[] = {(char)0xc3, (char)0xa9, '\0'};
    static const struct
    {
        const char *Input;
        size_t Limit;
        size_t Expected;
    } Cases[] =
    {
        {"", 1, 0},
        {"abc", 0, 0},
        {"abc", 2, 2},
        {"abc", 4, 3},
        {Unterminated, sizeof(Unterminated), sizeof(Unterminated)},
        {Embedded, sizeof(Embedded), 1},
        {Bytes, sizeof(Bytes), 2},
    };
    size_t (__cdecl *volatile Length)(const char *, size_t) = strnlen;

    for (unsigned int i = 0; i < _countof(Cases); ++i)
    {
        size_t Count = Length(Cases[i].Input, Cases[i].Limit);
        ok(Count == Cases[i].Expected, "Case %u: got %Iu bytes, expected %Iu\n",
           i, Count, Cases[i].Expected);
    }
}
