/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover bounded wide string lengths
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

START_TEST(wcsnlen)
{
    static const wchar_t Unfinished[] = { L'a', L'b', L'c' };
    static const wchar_t EmbeddedNull[] = { L'a', L'\0', L'b', L'\0' };
    static const wchar_t Utf16[] = { 0xd83d, 0xde00, L'!', L'\0' };
    static const struct
    {
        const wchar_t *Text;
        size_t Bound;
        size_t Expected;
    } Cases[] =
    {
        { L"", 4, 0 },
        { L"abc", 0, 0 },
        { Unfinished, 2, 2 },
        { Unfinished, ARRAYSIZE(Unfinished), ARRAYSIZE(Unfinished) },
        { EmbeddedNull, ARRAYSIZE(EmbeddedNull), 1 },
        { Utf16, 1, 1 },
        { Utf16, 2, 2 },
        { Utf16, ARRAYSIZE(Utf16), 3 },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        size_t Length = wcsnlen(Cases[Index].Text, Cases[Index].Bound);

        ok(Length == Cases[Index].Expected, "Case %u returned length %Iu, expected %Iu\n",
           Index, Length, Cases[Index].Expected);
    }
}
