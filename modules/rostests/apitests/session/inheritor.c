/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Report whether a process inherited a given window station handle, without connecting to win32k
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <windows.h>
#include <stdio.h>
#include "station_report.h"

static BOOL
IsWindowStationHandle(HANDLE Handle)
{
    typedef LONG (NTAPI *PQUERY_OBJECT)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    PQUERY_OBJECT Query = (PQUERY_OBJECT)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryObject");
    union
    {
        struct
        {
            USHORT Length;
            USHORT MaximumLength;
            PWSTR Buffer;
        } Name;
        UCHAR Buffer[512];
    } Type;

    if (!Query || Query(Handle, 2, &Type, sizeof(Type), NULL) < 0 || !Type.Name.Buffer)
        return FALSE;
    return Type.Name.Length == sizeof(L"WindowStation") - sizeof(WCHAR) &&
           !memcmp(Type.Name.Buffer, L"WindowStation", Type.Name.Length);
}

int wmain(int argc, WCHAR **argv)
{
    STATION_REPORT Report = { 0 };
    WCHAR Path[MAX_PATH], *End;
    ULONG_PTR Value;
    DWORD Written;
    HANDLE File, Candidate;
    BOOL Success;

    UNREFERENCED_PARAMETER(StationEventName);
    if (argc != 5 || wcslen(argv[1]) != STATION_NONCE_LENGTH || wcslen(argv[4]) != 1 ||
        !StationReportPath(Path, argv[1], argv[4][0]))
    {
        return 1;
    }
    Value = (ULONG_PTR)_wcstoui64(argv[2], &End, 16);
    if (*End != 0)
        return 1;
    Candidate = (HANDLE)Value;

    Report.ProcessId = GetCurrentProcessId();
    Report.Value[SV_INHERIT_HANDLE] = (DWORD)Value;
    Report.Value[SV_INHERIT_TOKEN] = wcstoul(argv[3], &End, 16);
    if (*End != 0)
        return 1;
    Report.Value[SV_INHERIT_PRESENT] = Candidate != NULL && IsWindowStationHandle(Candidate);
    Report.Stage = 1;
    Report.Sequence = 1;
    File = CreateFileW(Path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return 1;
    Success = WriteFile(File, &Report, sizeof(Report), &Written, NULL) && Written == sizeof(Report);
    CloseHandle(File);
    return Success ? 0 : 1;
}
