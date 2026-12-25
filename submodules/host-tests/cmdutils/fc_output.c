/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise FC redirected output with controlled write results
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void VOID;
typedef int BOOL, HANDLE;
typedef uint32_t DWORD;
typedef char CHAR;
typedef const wchar_t *PCWSTR;

#define CP_ACP 0
#define INVALID_HANDLE_VALUE (-1)
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

enum { Complete, Partial, Fail, Zero, PartialFail, PartialZero };
static const CHAR Encoded[] = "a\x81\x40z\r\n";
static DWORD Stream, Calls, Sent;
static int Case;

#define GetStdHandle(id) ((HANDLE)(id))
#define GetConsoleMode(handle, mode) ((void)(mode), 0)
#define WriteConsoleW(handle, text, length, written, reserved) abort()

static int
WideCharToMultiByte(unsigned Page, DWORD Flags, PCWSTR Text, int Length, CHAR *Buffer,
                    size_t Capacity, const CHAR *Default, BOOL *Used)
{
    CHECK(Page == CP_ACP && !Flags && !Default && !Used);
    CHECK(Length == 5 && !memcmp(Text, L"a\x3000z\r\n", 5 * sizeof(*Text)));
    CHECK(Capacity >= sizeof(Encoded) - 1);
    memcpy(Buffer, Encoded, sizeof(Encoded) - 1);
    return sizeof(Encoded) - 1;
}

static BOOL
WriteFile(HANDLE Handle, const VOID *Data, DWORD Size, DWORD *Written, VOID *Overlapped)
{
    CHECK(Handle == (HANDLE)Stream && !Overlapped && Size);
    CHECK(Size == sizeof(Encoded) - 1 - Sent);
    CHECK(memcmp(Data, Encoded + Sent, Size) == 0);
    ++Calls;
    CHECK(Calls <= 3);
    if (Case == Fail || Case == Zero || (Case >= PartialFail && Calls == 2))
    {
        *Written = 0;
        return Case == Zero || Case == PartialZero;
    }
    *Written = Case == Complete || Size <= 2 ? Size : 2;
    Sent += *Written;
    return 1;
}

#include "fc_output.h"

int
main(void)
{
    static const DWORD ExpectedBytes[] = { 6, 6, 0, 0, 2, 2 };
    static const DWORD ExpectedCalls[] = { 1, 3, 1, 1, 2, 2 };
    int Failures = 0;

    for (Stream = 1; Stream <= 2; ++Stream)
    {
        for (Case = Complete; Case <= PartialZero; ++Case)
        {
            Calls = Sent = 0;
            WriteText(Stream, L"a\x3000z\r\n", 5);
            if (Sent != ExpectedBytes[Case] || Calls != ExpectedCalls[Case])
            {
                fprintf(stderr, "stream %u case %d wrote %u bytes in %u calls\n", Stream, Case, Sent, Calls);
                ++Failures;
            }
        }
    }
    return Failures != 0;
}
