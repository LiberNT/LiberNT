/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test GetThreadInformation with ThreadAbsoluteCpuPriority
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef BOOL (WINAPI *PFN_GET_THREAD_INFORMATION)(HANDLE, THREAD_INFORMATION_CLASS, PVOID, DWORD);

START_TEST(ThreadAbsolutePriority)
{
    static const struct { int Relative; LONG Absolute; } Cases[] =
    {
        { THREAD_PRIORITY_IDLE, 1 },
        { THREAD_PRIORITY_LOWEST, 6 },
        { THREAD_PRIORITY_NORMAL, 8 },
        { THREAD_PRIORITY_HIGHEST, 10 },
        { THREAD_PRIORITY_TIME_CRITICAL, 15 },
    };
    PFN_GET_THREAD_INFORMATION pGetThreadInformation;
    LONG Priority;
    BOOL Result;
    ULONG i;

    pGetThreadInformation = (PFN_GET_THREAD_INFORMATION)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
                                                                       "GetThreadInformation");
    ok(pGetThreadInformation != NULL, "GetThreadInformation is not exported\n");
    if (!pGetThreadInformation)
        return;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        ok(SetThreadPriority(GetCurrentThread(), Cases[i].Relative), "SetThreadPriority failed %lu\n", GetLastError());
        Priority = -1;
        Result = pGetThreadInformation(GetCurrentThread(), ThreadAbsoluteCpuPriority, &Priority, sizeof(Priority));
        ok(Result, "relative %d: GetThreadInformation failed %lu\n", Cases[i].Relative, GetLastError());
        ok(Priority == Cases[i].Absolute, "relative %d: absolute priority %ld, expected %ld\n", Cases[i].Relative,
           Priority, Cases[i].Absolute);
    }
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
}
