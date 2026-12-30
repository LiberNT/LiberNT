/*
 * PROJECT:     LiberNT System Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start a helper process on the drive letters of the installed system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <ndk/psfuncs.h>
#include <ndk/rtlfuncs.h>

#include "childproc.h"

/* A process finds its drive letters through its logon session, so a map that was set on this process is not inherited */
DWORD
StartProcessOnDosDevices(
    _In_ PCWSTR Application,
    _Inout_ PWSTR CommandLine,
    _In_opt_ HANDLE DosDevices,
    _Out_ PHANDLE Process)
{
    PROCESS_INFORMATION ProcessInformation;
    STARTUPINFOW StartupInfo;
    NTSTATUS Status;

    *Process = NULL;
    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    if (!CreateProcessW(Application, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, NULL,
                        &StartupInfo, &ProcessInformation))
    {
        return GetLastError();
    }

    if (DosDevices)
    {
        Status = NtSetInformationProcess(ProcessInformation.hProcess, ProcessDeviceMap, &DosDevices, sizeof(DosDevices));
        if (!NT_SUCCESS(Status))
        {
            TerminateProcess(ProcessInformation.hProcess, RtlNtStatusToDosError(Status));
            CloseHandle(ProcessInformation.hThread);
            CloseHandle(ProcessInformation.hProcess);
            return RtlNtStatusToDosError(Status);
        }
    }

    ResumeThread(ProcessInformation.hThread);
    CloseHandle(ProcessInformation.hThread);
    *Process = ProcessInformation.hProcess;
    return ERROR_SUCCESS;
}
