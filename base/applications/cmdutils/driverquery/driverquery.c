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

typedef enum
{
    TableFormat,
    ListFormat,
    CsvFormat
} OUTPUT_FORMAT;

typedef struct
{
    OUTPUT_FORMAT Format;
    BOOL NoHeader;
} OPTIONS;

static const WCHAR *const Columns[] =
{
    L"Module Name", L"Display Name", L"Driver Type", L"Link Date"
};

VOID
GetDriverLinkDate(SC_HANDLE Manager, PCWSTR Name, PWSTR Date, DWORD DateLength);

static BOOL
ParseOptions(int Count, PWSTR *Arguments, OPTIONS *Options)
{
    static const WCHAR *const Formats[] = { L"TABLE", L"LIST", L"CSV" };
    BOOL FormatSpecified = FALSE;
    UINT Format;
    int Index;

    for (Index = 1; Index < Count; ++Index)
    {
        if (!_wcsicmp(Arguments[Index], L"/NH") && !Options->NoHeader)
        {
            Options->NoHeader = TRUE;
            continue;
        }
        if (_wcsicmp(Arguments[Index], L"/FO") || FormatSpecified || Index + 1 == Count)
            return FALSE;

        ++Index;
        for (Format = 0; Format < ARRAYSIZE(Formats); ++Format)
        {
            if (!_wcsicmp(Arguments[Index], Formats[Format]))
                break;
        }
        if (Format == ARRAYSIZE(Formats))
            return FALSE;

        Options->Format = (OUTPUT_FORMAT)Format;
        FormatSpecified = TRUE;
    }
    return Options->Format != ListFormat || !Options->NoHeader;
}

static VOID
PrintCsvField(PCWSTR Value)
{
    PCWSTR Quote;

    ConPuts(StdOut, L"\"");
    while ((Quote = wcschr(Value, L'\"')) != NULL)
    {
        ConPrintf(StdOut, L"%.*ls\"\"", (int)(Quote - Value), Value);
        Value = Quote + 1;
    }
    ConPrintf(StdOut, L"%ls\"", Value);
}

static VOID
PrintRow(OUTPUT_FORMAT Format, const WCHAR *const *Values)
{
    UINT Index;

    switch (Format)
    {
        case TableFormat:
            ConPrintf(StdOut, L"%-12.12ls %-22.22ls %-13.13ls %ls\n",
                      Values[0], Values[1], Values[2], Values[3]);
            break;

        case ListFormat:
            for (Index = 0; Index < ARRAYSIZE(Columns); ++Index)
                ConPrintf(StdOut, L"%ls: %ls\n", Columns[Index], Values[Index]);
            ConPuts(StdOut, L"\n");
            break;

        case CsvFormat:
            for (Index = 0; Index < ARRAYSIZE(Columns); ++Index)
            {
                if (Index)
                    ConPuts(StdOut, L",");
                PrintCsvField(Values[Index]);
            }
            ConPuts(StdOut, L"\n");
            break;
    }
}

static VOID
PrintDriver(SC_HANDLE Manager, const ENUM_SERVICE_STATUS_PROCESSW *Driver, OUTPUT_FORMAT Format)
{
    WCHAR Date[128];
    DWORD DriverType = Driver->ServiceStatusProcess.dwServiceType;
    PCWSTR Type = (DriverType & (SERVICE_FILE_SYSTEM_DRIVER | SERVICE_RECOGNIZER_DRIVER)) ?
                  L"File System" : L"Kernel";
    PCWSTR Values[] = { Driver->lpServiceName, Driver->lpDisplayName, Type, Date };

    Date[0] = UNICODE_NULL;
    GetDriverLinkDate(Manager, Driver->lpServiceName, Date, ARRAYSIZE(Date));
    PrintRow(Format, Values);
}

static DWORD
PrintDrivers(const OPTIONS *Options)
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

    if (!Options->NoHeader && Options->Format != ListFormat)
    {
        PrintRow(Options->Format, Columns);
        if (Options->Format == TableFormat)
            ConPuts(StdOut, L"============ ====================== ============= ======================\n");
    }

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
            PrintDriver(Manager, &Buffer[Index], Options->Format);
    } while (Error == ERROR_MORE_DATA);

    HeapFree(Heap, 0, Buffer);
    CloseServiceHandle(Manager);
    return Error;
}

int
wmain(int argc, WCHAR **argv)
{
    OPTIONS Options = { TableFormat, FALSE };
    DWORD Error;

    ConInitStdStreams();
    if (argc == 2 && !_wcsicmp(argv[1], L"/?"))
    {
        ConPuts(StdOut, L"DRIVERQUERY [/FO TABLE | LIST | CSV] [/NH]\n"
                        L"List locally installed driver services. Use /NH with TABLE or CSV to omit the headings.\n");
        return 0;
    }
    if (!ParseOptions(argc, argv, &Options))
    {
        ConPuts(StdErr, L"Invalid option. Run DRIVERQUERY /? for usage.\n");
        return 1;
    }

    Error = PrintDrivers(&Options);
    if (Error != ERROR_SUCCESS)
    {
        ConPrintf(StdErr, L"Could not query installed drivers (error %lu).\n", Error);
        return 1;
    }
    return 0;
}
