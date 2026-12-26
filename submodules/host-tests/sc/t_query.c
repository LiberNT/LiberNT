/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     EnumServices returns a result only for an enumeration that succeeded, and leaves the manager, the buffer and the error report alone otherwise
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcheck.h>

typedef unsigned DWORD;
typedef int BOOL, ENUM_SERVICE_STATUS_PROCESS;
typedef const char *LPCTSTR;
typedef unsigned char *LPBYTE;
typedef void *SC_HANDLE;

enum { Partial, Empty, Success, ProbeFailure, AllocationFailure, Scenarios };

static int Mode, Closed, Released, Reported, Entry;

#define SC_MANAGER_ENUMERATE_SERVICE 0
#define SC_ENUM_PROCESS_INFO 0
#define ERROR_MORE_DATA 234
#define OpenSCManager(machine, database, access) (&Entry)
#define CloseServiceHandle(handle) (++Closed)
#define ReportLastError() (++Reported)
#define GetLastError() (Mode == ProbeFailure ? 5 : ERROR_MORE_DATA)
#define HeapAlloc(heap, flags, size) (Mode == AllocationFailure ? NULL : &Entry)
#define HeapFree(heap, flags, block) (++Released)

static BOOL EnumServicesStatusEx(SC_HANDLE Handle, int Level, DWORD Type, DWORD State, LPBYTE Buffer, DWORD Size,
                                 DWORD *Needed, DWORD *Count, DWORD *Resume, LPCTSTR Group)
{
    (void)Handle; (void)Level; (void)Type; (void)State; (void)Buffer; (void)Resume; (void)Group;
    *Needed = sizeof(Entry);
    *Count = Size && Mode != Empty;
    return Size && Mode != Partial;
}

#include "sc_query_code.h"

int main(void)
{
    /* count, output, closes, frees, reports: a failed probe, a failed allocation, a partial and an empty reply each close the manager once */
    static const DWORD Expected[Scenarios][5] = {
        /* Partial */          { 0, 0, 1, 1, 1 },
        /* Empty */            { 0, 0, 1, 1, 0 },
        /* Success */          { 1, 1, 1, 0, 0 },
        /* ProbeFailure */     { 0, 0, 1, 0, 1 },
        /* AllocationFailure */{ 0, 0, 1, 0, 1 }
    };

    for (Mode = Partial; Mode < Scenarios; ++Mode)
    {
        ENUM_SERVICE_STATUS_PROCESS *Out = NULL;
        DWORD Count = EnumServices(&Out, 0, 0, Mode == Partial ? sizeof(Entry) : 0, 0, NULL);

        HOST_CHECK_MSG(Count == Expected[Mode][0], "mode %d: count %u, expected %u", Mode, Count, Expected[Mode][0]);
        HOST_CHECK_MSG((Out != NULL) == Expected[Mode][1], "mode %d: output %s, expected %s", Mode, Out ? "set" : "NULL",
                       Expected[Mode][1] ? "set" : "NULL");
        HOST_CHECK_MSG(Closed == 1, "mode %d: the manager was closed %d times", Mode, Closed);
        HOST_CHECK_MSG(Released == Expected[Mode][3], "mode %d: the buffer was released %d times, expected %u", Mode, Released, Expected[Mode][3]);
        HOST_CHECK_MSG(Reported == Expected[Mode][4], "mode %d: the error was reported %d times, expected %u", Mode, Reported, Expected[Mode][4]);
        Closed = Released = Reported = 0;
    }
    return HOST_CHECK_DONE();
}
