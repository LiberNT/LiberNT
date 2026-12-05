/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     FlushProcessWriteBuffers called from several processors at once completes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define FLUSH_CALLS 200

static
DWORD
WINAPI
FlushThread(
    _In_ PVOID Parameter)
{
    ULONG Index;

    UNREFERENCED_PARAMETER(Parameter);
    for (Index = 0; Index < FLUSH_CALLS; Index++)
        FlushProcessWriteBuffers();
    return 0;
}

START_TEST(FlushProcessWriteBuffers)
{
    SYSTEM_INFO System;
    ULONG Index, Cpu;

    /* TODO: that the call reaches exactly the processors running a thread of the process needs a non-timing check */
    GetSystemInfo(&System);

    {
        HANDLE Flushers[4];
        ULONG Started = 0;
        DWORD Wait;

        for (Cpu = 0; Cpu < RTL_NUMBER_OF(Flushers) && Cpu < System.dwNumberOfProcessors; Cpu++)
        {
            Flushers[Started] = CreateThread(NULL, 0, FlushThread, NULL, CREATE_SUSPENDED, NULL);
            ok(Flushers[Started] != NULL, "CreateThread failed: %lu\n", GetLastError());
            if (!Flushers[Started])
                break;
            SetThreadAffinityMask(Flushers[Started], (DWORD_PTR)1 << Cpu);
            Started++;
        }
        for (Index = 0; Index < Started; Index++)
            ResumeThread(Flushers[Index]);
        Wait = WaitForMultipleObjects(Started, Flushers, TRUE, 30000);
        ok(Wait == WAIT_OBJECT_0, "%lu threads flushing at once did not finish: %lu\n", Started, Wait);
        for (Index = 0; Index < Started; Index++)
            CloseHandle(Flushers[Index]);
    }
}
