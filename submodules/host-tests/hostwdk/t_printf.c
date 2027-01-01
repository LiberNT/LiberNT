/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The host runtime narrow printf follows Windows argument widths
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <hostrt.h>
#include <stdio.h>
#include <string.h>

static void CheckIntegerWidths(void)
{
    char Text[128];
    unsigned long long Packed = 0x100000077ULL;
    int Length = _snprintf(Text, sizeof(Text), "%lu %lx %I32u %I64u %I64x", Packed, Packed, Packed, Packed, Packed);

    HOST_CHECK(Length == (int)strlen("119 77 119 4294967415 100000077"));
    HOST_CHECK(!strcmp(Text, "119 77 119 4294967415 100000077"));

    Length = _snprintf(Text, sizeof(Text), "%hu %hhu", 65836, 65836);
    HOST_CHECK(Length == (int)strlen("300 44"));
    HOST_CHECK(!strcmp(Text, "300 44"));
}

static void CheckStrings(void)
{
    char Text[128];
    static const WCHAR Wide[] = L"wide";
    static const char Narrow[] = "narrow";
    int Length = _snprintf(Text, sizeof(Text), "%s|%ls|%S|%hs", Narrow, Wide, Wide, Narrow);

    HOST_CHECK(Length == (int)strlen("narrow|wide|wide|narrow"));
    HOST_CHECK(!strcmp(Text, "narrow|wide|wide|narrow"));

    Length = _snprintf(Text, sizeof(Text), "%c|%C|%hc|%lc|%wc", 'a', L'b', L'c', L'd', L'e');
    HOST_CHECK(Length == (int)strlen("a|b|c|d|e"));
    HOST_CHECK(!strcmp(Text, "a|b|c|d|e"));

    Length = _snprintf(Text, sizeof(Text), "%c|%hc", (char)0xe9, (char)0xe9);
    HOST_CHECK(Length == 3);
    HOST_CHECK((UCHAR)Text[0] == 0xe9 && Text[1] == '|' && (UCHAR)Text[2] == 0xe9);
}

static void CheckFormatting(void)
{
    char Text[128];
    unsigned long long Packed = 0x100000077ULL;
    int Length = _snprintf(Text, sizeof(Text), "%0*lu %.1f", 8, Packed, 2.5);

    HOST_CHECK(Length == (int)strlen("00000119 2.5"));
    HOST_CHECK(!strcmp(Text, "00000119 2.5"));
}

static void CheckNullNtStrings(void)
{
    char Text[128];
    WCHAR WideText[128];
    ANSI_STRING Ansi = {4, 4, NULL};
    UNICODE_STRING Wide = {4, 4, NULL};
    int Length = _snprintf(Text, sizeof(Text), "%Z|%wZ", &Ansi, &Wide);
    int WideLength = _snwprintf(WideText, ARRAYSIZE(WideText), L"%Z|%wZ", &Ansi, &Wide);

    HOST_CHECK(Length == (int)strlen("(null)|(null)"));
    HOST_CHECK(!strcmp(Text, "(null)|(null)"));
    HOST_CHECK(WideLength == (int)wcslen(L"(null)|(null)"));
    HOST_CHECK(!wcscmp(WideText, L"(null)|(null)"));
}

static void CheckBufferLimits(void)
{
    static const char Expected[][5] = {"XXXXX", "1XXXX", "11XXX", "119XX", "119\0X"};
    char Text[5];
    size_t Count;
    int Length;

    for (Count = 0; Count < ARRAYSIZE(Expected); Count++)
    {
        memset(Text, 'X', sizeof(Text));
        Length = _snprintf(Text, Count, "%lu", (ULONG)119);
        HOST_CHECK(Length == (Count < 3 ? -1 : 3));
        HOST_CHECK(!memcmp(Text, Expected[Count], sizeof(Text)));

        memset(Text, 'X', sizeof(Text));
        Length = _snprintf(Text, Count, "%ls", L"119");
        HOST_CHECK(Length == (Count < 3 ? -1 : 3));
        HOST_CHECK(!memcmp(Text, Expected[Count], sizeof(Text)));
    }

    /* a null destination at count zero is the length probe, and an empty
       result is not truncation: genuine Windows 11 msvcrt and ntdll both
       return the needed count for the probe and zero for empty output */
    Length = _snprintf(NULL, 0, "%lu", (ULONG)119);
    HOST_CHECK(Length == 3);
    Length = _snprintf(NULL, 0, "%ls", L"119");
    HOST_CHECK(Length == 3);
    memset(Text, 'X', sizeof(Text));
    Length = _snprintf(Text, 0, "");
    HOST_CHECK(Length == 0);
    HOST_CHECK(!memcmp(Text, "XXXXX", sizeof(Text)));
    Length = _snprintf(NULL, 0, "");
    HOST_CHECK(Length == 0);
}

int main(void)
{
    CheckIntegerWidths();
    CheckStrings();
    CheckFormatting();
    CheckNullNtStrings();
    CheckBufferLimits();
    return HOST_CHECK_DONE();
}
