/*
 * PROJECT:     LiberNT DriverQuery
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display the locally installed driver services
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <wchar.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <winsvc.h>
#include <conutils.h>

#include "imageinfo.h"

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
    BOOL Verbose;
} OPTIONS;

typedef struct
{
    PCWSTR Name;
    int Width;
} COLUMN;

static const COLUMN Columns[] =
{
    { L"Module Name", 12 }, { L"Display Name", 22 }, { L"Driver Type", 13 }, { L"Link Date", 0 }
};

static const COLUMN VerboseColumns[] =
{
    { L"Module Name", 12 }, { L"Display Name", 22 }, { L"Description", 22 },
    { L"Driver Type", 13 }, { L"Start Mode", 10 }, { L"State", 10 }, { L"Status", 10 },
    { L"Accept Stop", 11 }, { L"Accept Pause", 12 }, { L"Paged Pool(bytes)", 17 },
    { L"Code(bytes)", 11 }, { L"BSS(bytes)", 10 }, { L"Link Date", 22 },
    { L"Path", 48 }, { L"Init(bytes)", 11 }
};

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
        if (!_wcsicmp(Arguments[Index], L"/V") && !Options->Verbose)
        {
            Options->Verbose = TRUE;
            continue;
        }
        /* TODO: /S, /U and /P remote queries and the /SI signed-driver report are not implemented */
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
PrintRow(const OPTIONS *Options, const WCHAR *const *Values)
{
    const COLUMN *Fields = Options->Verbose ? VerboseColumns : Columns;
    UINT Count = Options->Verbose ? ARRAYSIZE(VerboseColumns) : ARRAYSIZE(Columns);
    UINT Index;
    PCWSTR Value;

    for (Index = 0; Index < Count; ++Index)
    {
        Value = Values ? Values[Index] : Fields[Index].Name;
        switch (Options->Format)
        {
            case TableFormat:
                if (Index)
                    ConPuts(StdOut, L" ");
                if (Fields[Index].Width)
                    ConPrintf(StdOut, L"%-*.*ls", Fields[Index].Width, Fields[Index].Width, Value);
                else
                    ConPuts(StdOut, Value);
                break;

            case ListFormat:
                if (Options->Verbose)
                    ConPrintf(StdOut, L"%ls:%*ls%ls\n", Fields[Index].Name,
                              19 - (int)wcslen(Fields[Index].Name), L"", Value);
                else
                    ConPrintf(StdOut, L"%ls: %ls\n", Fields[Index].Name, Value);
                break;

            case CsvFormat:
                if (Index)
                    ConPuts(StdOut, L",");
                PrintCsvField(Value);
                break;
        }
    }
    ConPuts(StdOut, L"\n");
}

static VOID
PrintTableDivider(const OPTIONS *Options)
{
    static const WCHAR Rule[] = L"================================================";
    const COLUMN *Fields = Options->Verbose ? VerboseColumns : Columns;
    UINT Count = Options->Verbose ? ARRAYSIZE(VerboseColumns) : ARRAYSIZE(Columns);
    UINT Index;

    for (Index = 0; Index < Count; ++Index)
        ConPrintf(StdOut, L"%ls%.*ls", Index ? L" " : L"", Fields[Index].Width ? Fields[Index].Width : 22, Rule);
    ConPuts(StdOut, L"\n");
}

static QUERY_SERVICE_CONFIGW *
ReadDriverConfig(SC_HANDLE Service)
{
    QUERY_SERVICE_CONFIGW *Config;
    DWORD Needed;

    if (QueryServiceConfigW(Service, NULL, 0, &Needed) || GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return NULL;
    Config = HeapAlloc(GetProcessHeap(), 0, Needed);
    if (!Config || QueryServiceConfigW(Service, Config, Needed, &Needed))
        return Config;
    HeapFree(GetProcessHeap(), 0, Config);
    return NULL;
}

static PCWSTR
DriverState(DWORD State)
{
    static const WCHAR *const Names[] =
    {
        L"", L"Stopped", L"Start Pending", L"Stop Pending", L"Running",
        L"Continue Pending", L"Pause Pending", L"Paused"
    };

    return State < ARRAYSIZE(Names) ? Names[State] : L"";
}

static PCWSTR
DriverStartMode(const QUERY_SERVICE_CONFIGW *Config)
{
    static const WCHAR *const Names[] = { L"Boot", L"System", L"Auto", L"Manual", L"Disabled" };

    return Config && Config->dwStartType < ARRAYSIZE(Names) ? Names[Config->dwStartType] : L"";
}

static VOID
FormatImageSize(ULONGLONG Size, PWSTR Grouped, int Length)
{
    WCHAR Value[32];
    NUMBERFMTW Format = { 0, 1, 3, L".", L",", 1 };

    _snwprintf(Value, ARRAYSIZE(Value), L"%I64u", Size);
    if (!GetNumberFormatW(LOCALE_INVARIANT, 0, Value, &Format, Grouped, Length))
        Grouped[0] = UNICODE_NULL;
}

static VOID
PrintDriver(SC_HANDLE Manager, const ENUM_SERVICE_STATUS_PROCESSW *Driver, const OPTIONS *Options)
{
    const SERVICE_STATUS_PROCESS *Status = &Driver->ServiceStatusProcess;
    BOOL FileSystem = (Status->dwServiceType & (SERVICE_FILE_SYSTEM_DRIVER | SERVICE_RECOGNIZER_DRIVER)) != 0;
    PCWSTR Type = FileSystem ? L"File System" : L"Kernel";
    WCHAR Date[128] = L"", Path[MAX_PATH] = L"";
    WCHAR Paged[32] = L"", Code[32] = L"", Bss[32] = L"", Init[32] = L"";
    DRIVER_IMAGE_SIZES Sizes = { 0 };
    SC_HANDLE Service;
    QUERY_SERVICE_CONFIGW *Config = NULL;
    PCWSTR Values[] = { Driver->lpServiceName, Driver->lpDisplayName, Type, Date };
    PCWSTR VerboseValues[] =
    {
        Driver->lpServiceName, Driver->lpDisplayName, Driver->lpDisplayName,
        FileSystem ? L"File System " : L"Kernel ",
        L"", DriverState(Status->dwCurrentState),
        Status->dwWin32ExitCode == ERROR_SUCCESS || Status->dwWin32ExitCode == ERROR_SERVICE_NEVER_STARTED ?
            L"OK" : L"Error",
        Status->dwControlsAccepted & SERVICE_ACCEPT_STOP ? L"TRUE" : L"FALSE",
        Status->dwControlsAccepted & SERVICE_ACCEPT_PAUSE_CONTINUE ? L"TRUE" : L"FALSE",
        Paged, Code, Bss, Date, Path, Init
    };

    Service = OpenServiceW(Manager, Driver->lpServiceName, SERVICE_QUERY_CONFIG);
    if (Service)
    {
        Config = ReadDriverConfig(Service);
        CloseServiceHandle(Service);
    }
    if (Config)
        GetDriverImageInfo(Config->lpBinaryPathName, Path, ARRAYSIZE(Path), Date, ARRAYSIZE(Date),
                           Options->Verbose ? &Sizes : NULL);
    if (Options->Verbose)
    {
        VerboseValues[4] = DriverStartMode(Config);
        if (Sizes.SizesValid)
        {
            FormatImageSize(Sizes.Paged, Paged, ARRAYSIZE(Paged));
            FormatImageSize(Sizes.Code, Code, ARRAYSIZE(Code));
            FormatImageSize(Sizes.Bss, Bss, ARRAYSIZE(Bss));
            FormatImageSize(Sizes.Init, Init, ARRAYSIZE(Init));
        }
        PrintRow(Options, VerboseValues);
    }
    else
    {
        PrintRow(Options, Values);
    }
    if (Config)
        HeapFree(GetProcessHeap(), 0, Config);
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

    if (Options->Verbose && Options->Format != CsvFormat && !Options->NoHeader)
        ConPuts(StdOut, L"\n");
    if (!Options->NoHeader && Options->Format != ListFormat)
    {
        PrintRow(Options, NULL);
        if (Options->Format == TableFormat)
            PrintTableDivider(Options);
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
            PrintDriver(Manager, &Buffer[Index], Options);
    } while (Error == ERROR_MORE_DATA);

    HeapFree(Heap, 0, Buffer);
    CloseServiceHandle(Manager);
    return Error;
}

int
wmain(int argc, WCHAR **argv)
{
    OPTIONS Options = { TableFormat, FALSE, FALSE };
    DWORD Error;

    ConInitStdStreams();
    if (argc == 2 && !_wcsicmp(argv[1], L"/?"))
    {
        ConPuts(StdOut, L"DRIVERQUERY [/V] [/FO TABLE | LIST | CSV] [/NH]\n"
                        L"List locally installed driver services. Use /V to show driver details.\n"
                        L"Use /NH with TABLE or CSV to omit the headings.\n");
        return 0;
    }
    if (!ParseOptions(argc, argv, &Options))
    {
        ConPuts(StdErr, L"ERROR: Invalid syntax.\nType \"DRIVERQUERY /?\" for usage.\n");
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
