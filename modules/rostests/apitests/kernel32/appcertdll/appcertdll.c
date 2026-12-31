/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Certification DLL for the ProcessCertification test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <winternl.h>
#include "record.h"

static APPCERT_RECORD *Record;

NTSTATUS
NTAPI
CreateProcessNotify(
    _In_ LPCWSTR ApplicationName,
    _In_ ULONG Reason)
{
    LONG i;

    if (!Record)
        return 0;
    i = Record->Calls++;
    if (i < APPCERT_CALLS)
    {
        Record->Reasons[i] = Reason;
        lstrcpynW(Record->Paths[i], ApplicationName, MAX_PATH);
    }
    return Reason == 1 ? Record->Answer : 0;
}

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_ PVOID Reserved)
{
    HANDLE Section;

    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(Reserved);

    if (Reason != DLL_PROCESS_ATTACH)
        return TRUE;
    Section = OpenFileMappingW(FILE_MAP_WRITE, FALSE, APPCERT_RECORD_NAME);
    if (Section)
    {
        Record = MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, sizeof(*Record));
        CloseHandle(Section);
    }
    if (Record)
        Record->Loads++;
    return TRUE;
}
