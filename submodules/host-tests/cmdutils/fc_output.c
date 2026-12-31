/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise FC redirected output with controlled write results
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/applications/cmdutils/fc/fc.c"
#include <hostcheck.h>

enum { Complete, Partial, Fail, Zero, PartialFail, PartialZero };
static const CHAR Encoded[] = "a\x81\x40z\r\n";
static DWORD Stream, Calls, Sent;
static int Case;

HANDLE WINAPI GetStdHandle(DWORD Id) { return (HANDLE)(ULONG_PTR)Id; }
BOOL WINAPI GetConsoleMode(HANDLE Handle, LPDWORD Mode) { return FALSE; }

INT WINAPI
WideCharToMultiByte(UINT Page, DWORD Flags, LPCWSTR Text, INT Length, LPSTR Buffer, INT Capacity, LPCSTR Default, LPBOOL Used)
{
    HOST_CHECK(Page == CP_ACP && !Flags && !Default && !Used);
    HOST_CHECK(Length == 5 && !memcmp(Text, L"a\x3000z\r\n", 5 * sizeof(*Text)));
    HOST_CHECK(Capacity >= (INT)sizeof(Encoded) - 1);
    memcpy(Buffer, Encoded, sizeof(Encoded) - 1);
    return sizeof(Encoded) - 1;
}

BOOL WINAPI
WriteFile(HANDLE Handle, LPCVOID Data, DWORD Size, LPDWORD Written, LPOVERLAPPED Overlapped)
{
    HOST_CHECK(Handle == (HANDLE)(ULONG_PTR)Stream && !Overlapped && Size);
    HOST_CHECK(Size == sizeof(Encoded) - 1 - Sent && !memcmp(Data, Encoded + Sent, Size));
    ++Calls;
    HOST_CHECK(Calls <= 3);
    if (Case == Fail || Case == Zero || (Case >= PartialFail && Calls == 2))
    {
        *Written = 0;
        return Case == Zero || Case == PartialZero;
    }
    *Written = Case == Complete || Size <= 2 ? Size : 2;
    Sent += *Written;
    return TRUE;
}

int
main(void)
{
    static const DWORD ExpectedBytes[] = { 6, 6, 0, 0, 2, 2 };
    static const DWORD ExpectedCalls[] = { 1, 3, 1, 1, 2, 2 };

    for (Stream = 1; Stream <= 2; ++Stream)
    {
        for (Case = Complete; Case <= PartialZero; ++Case)
        {
            Calls = Sent = 0;
            WriteText(Stream, L"a\x3000z\r\n", 5);
            HOST_CHECK_MSG(Sent == ExpectedBytes[Case] && Calls == ExpectedCalls[Case], "stream %u case %d: %u bytes in %u calls",
                           (unsigned)Stream, Case, (unsigned)Sent, (unsigned)Calls);
        }
    }
    return HOST_CHECK_DONE();
}
