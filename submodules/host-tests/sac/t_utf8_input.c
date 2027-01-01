/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The console driver decodes typed UTF-8 one byte at a time and drops malformed sequences
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/sac/driver/utf8.c"
#include <hostrt.h>

ULONG SACDebug;

static VOID Decode(PCSTR What, PCSTR Input, ULONG Length, PCWSTR Expected)
{
    CHAR State[4] = { 0 };
    WCHAR Output[16] = { 0 };
    ULONG Count = 0, i;

    for (i = 0; i < Length; i++)
    {
        WCHAR Value = 0xDEAD;

        if (SacTranslateUtf8ToUnicode(Input[i], State, &Value))
            Output[Count++] = Value;
        else
            HOST_CHECK_MSG(Value == 0xDEAD, "%s: byte %u gave a character without saying so", What, i);
    }
    HOST_CHECK_MSG(Count == wcslen(Expected) && !memcmp(Output, Expected, Count * sizeof(WCHAR)),
                   "%s: %u characters, first %#x, instead of %zu, first %#x", What, Count, Output[0],
                   (size_t)wcslen(Expected), Expected[0]);
}

static VOID CheckEveryCharacter(VOID)
{
    CHAR State[4] = { 0 };
    ULONG Character, Wrong = 0;

    for (Character = 0; Character < 0x10000; Character++)
    {
        CHAR Bytes[3];
        ULONG Size = 0, i, Results = 0;
        WCHAR Value = 0;

        if (Character < 0x80)
        {
            Bytes[Size++] = (CHAR)Character;
        }
        else if (Character < 0x800)
        {
            Bytes[Size++] = (CHAR)(0xC0 | (Character >> 6));
            Bytes[Size++] = (CHAR)(0x80 | (Character & 0x3F));
        }
        else
        {
            Bytes[Size++] = (CHAR)(0xE0 | (Character >> 12));
            Bytes[Size++] = (CHAR)(0x80 | ((Character >> 6) & 0x3F));
            Bytes[Size++] = (CHAR)(0x80 | (Character & 0x3F));
        }
        for (i = 0; i < Size; i++)
            Results += SacTranslateUtf8ToUnicode(Bytes[i], State, &Value) != FALSE;
        Wrong += Results != 1 || Value != Character;
    }
    HOST_CHECK_MSG(!Wrong, "%u of 65536 characters were not decoded", Wrong);
}

int main(void)
{
    Decode("plain text", "dir\r", 4, L"dir\r");
    Decode("two bytes", "\xC3\xA9", 2, L"\x00E9");
    Decode("three bytes", "\xE2\x82\xAC", 3, L"\x20AC");
    Decode("mixed text", "a\xC3\xA9" "b\xE2\x82\xAC" "c", 8, L"a\x00E9" L"b\x20AC" L"c");
    Decode("continuation alone", "\x80" "a", 2, L"a");
    Decode("too many continuations", "\xC3\xA9\xA9" "a", 4, L"\x00E9" L"a");
    Decode("text inside two bytes", "\xC3" "ab", 3, L"ab");
    Decode("text inside three bytes", "\xE2\x82" "a\xAC" "b", 5, L"ab");
    Decode("new lead inside a sequence", "\xE2\x82\xC3\xA9", 4, L"\x00E9");
    Decode("two bytes for a plain character", "\xC1\x81" "a", 3, L"a");
    Decode("three bytes for a short character", "\xE0\x81\x81" "a", 4, L"a");
    Decode("four bytes", "\xF0\x9F\x98\x80" "a", 5, L"a");
    Decode("bytes that never occur", "\xFE\xFF" "a", 3, L"a");
    CheckEveryCharacter();
    return HOST_CHECK_DONE();
}
