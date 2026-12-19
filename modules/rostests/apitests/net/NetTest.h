/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared helpers for black-box net.exe tests
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#ifndef NET_APITEST_H
#define NET_APITEST_H

#define NET_OUTPUT_LIMIT 65536

typedef struct _NET_CHILD_RESULT
{
    DWORD WaitResult;
    DWORD ExitCode;
    BOOL TimedOut;
    DWORD OutputLength;
    CHAR Output[NET_OUTPUT_LIMIT];
} NET_CHILD_RESULT;

BOOL FindNetExe(PSTR Path, DWORD PathSize);
BOOL RunNetChild(PCSTR Arguments, DWORD TimeoutMs, NET_CHILD_RESULT *Result);

#endif
