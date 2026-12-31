/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The host runtime formats a text that exactly fills its buffer, as the Windows C library does
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <ntifs.h>
#include <ntstrsafe.h>
#include <stdio.h>
#include <string.h>

static int Failures;

#define CHECK(Condition) \
    do { if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

int main(void)
{
    static const char *const Formats[] = { "%s", "%hs" };
    CHAR Text[9];
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Formats); i++)
    {
        memset(Text, 'x', sizeof(Text));
        CHECK(_snprintf(Text, 4, Formats[i], "abc") == 3 && !memcmp(Text, "abc\0x", 5));
        memset(Text, 'x', sizeof(Text));
        CHECK(_snprintf(Text, 4, Formats[i], "abcd") == 4 && !memcmp(Text, "abcdx", 5));
        memset(Text, 'x', sizeof(Text));
        CHECK(_snprintf(Text, 4, Formats[i], "abcde") == -1 && !memcmp(Text, "abcdx", 5));
    }
    memset(Text, 'x', sizeof(Text));
    CHECK(_snprintf(Text, 4, "%ws", L"abcd") == 4 && !memcmp(Text, "abcdx", 5));
    memset(Text, 'x', sizeof(Text));
    CHECK(_snprintf(Text, 4, "%ws", L"abcde") == -1 && !memcmp(Text, "abcdx", 5));

    CHECK(RtlStringCbPrintfA(Text, sizeof(Text), "%08lx", 0x1234abcdUL) == STATUS_SUCCESS && !strcmp(Text, "1234abcd"));
    CHECK(RtlStringCbPrintfA(Text, sizeof(Text), "%09lx", 0x1234abcdUL) == STATUS_BUFFER_OVERFLOW && !strcmp(Text, "01234abc"));
    return Failures != 0;
}
