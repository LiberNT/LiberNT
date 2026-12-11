/*
 * PROJECT:     LiberNT DriverQuery
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display the locally installed driver services
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <wchar.h>
#include <windef.h>
#include <winbase.h>
#include <winsvc.h>
#include <conutils.h>

VOID
GetDriverLinkDate(SC_HANDLE Manager, PCWSTR Name, PWSTR Date, DWORD DateLength);

static VOID
PrintRow(PCWSTR Module, PCWSTR DisplayName, PCWSTR Type, PCWSTR Date)
{
    ConPrintf(StdOut, L"%-12.12ls %-22.22ls %-13.13ls %ls\n", Module, DisplayName, Type, Date);
}

static VOID
PrintDriver(SC_HANDLE Manager, const ENUM_SERVICE_STATUS_PROCESSW *Driver)
{
    WCHAR Date[128];
    DWORD DriverType = Driver->ServiceStatusProcess.dwServiceType;
    PCWSTR Type = (DriverType & (SERVICE_FILE_SYSTEM_DRIVER | SERVICE_RECOGNIZER_DRIVER)) ?
                  L"File System" : L"Kernel";

    Date[0] = UNICODE_NULL;
    GetDriverLinkDate(Manager, Driver->lpServiceName, Date, ARRAYSIZE(Date));
    PrintRow(Driver->lpServiceName, Driver->lpDisplayName, Type, Date);
}

static DWORD
PrintDrivers(VOID)
{
    const DWORD Capacity = 64 * 1024;
    HANDLE Heap = GetProcessHeap();
    ENUM_SERVICE_STATUS_PROCESSW *Buffer;
    SC_HANDLE Manager;
    DWORD Needed, Returned, Resume = 0, Error, Index;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_ENUMERATE_SERVICE);
    if (!Manager)
        return GetLastError();

    Buffer = HeapAlloc(Heap, 0, Capacity);
    if (!Buffer)
    {
        CloseServiceHandle(Manager);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    PrintRow(L"Module Name", L"Display Name", L"Driver Type", L"Link Date");
    ConPuts(StdOut, L"============ ====================== ============= ======================\n");

    do
    {
        if (EnumServicesStatusExW(Manager, SC_ENUM_PROCESS_INFO, SERVICE_DRIVER, SERVICE_STATE_ALL,
                                  (LPBYTE)Buffer, Capacity, &Needed, &Returned, &Resume, NULL))
            Error = ERROR_SUCCESS;
        else
            Error = GetLastError();

        if (Error != ERROR_SUCCESS && Error != ERROR_MORE_DATA)
            break;
        if (Error == ERROR_MORE_DATA && !Returned)
        {
            Error = ERROR_INSUFFICIENT_BUFFER;
            break;
        }
        for (Index = 0; Index < Returned; ++Index)
            PrintDriver(Manager, &Buffer[Index]);
    } while (Error == ERROR_MORE_DATA);

    HeapFree(Heap, 0, Buffer);
    CloseServiceHandle(Manager);
    return Error;
}

int
wmain(int argc, WCHAR **argv)
{
    DWORD Error;

    ConInitStdStreams();
    if (argc == 2 && !_wcsicmp(argv[1], L"/?"))
    {
        ConPuts(StdOut, L"DRIVERQUERY\nList locally installed driver services.\n");
        return 0;
    }
    if (argc != 1)
    {
        ConPuts(StdErr, L"Invalid option. Run DRIVERQUERY /? for usage.\n");
        return 1;
    }

    Error = PrintDrivers();
    if (Error != ERROR_SUCCESS)
    {
        ConPrintf(StdErr, L"Could not query installed drivers (error %lu).\n", Error);
        return 1;
    }
    return 0;
}
