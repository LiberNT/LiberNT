/*
 * PROJECT:     LiberNT System Information
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Report configuration and memory information about the local computer
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#define WIN32_NO_STATUS
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <ipifcons.h>
#include <psapi.h>
#include <strsafe.h>
#include <ndk/rtlfuncs.h>
#include "resource.h"

#define VALUE_CAPACITY 1024
/* TODO: OS Manufacturer, OS Configuration, OS Build Type, Boot Device,
 * Domain, Logon Server, Hotfix(s), Hyper-V Requirements. */
#define FIELD_COUNT (IDS_NETWORK_ADAPTERS - IDS_HOST_NAME + 1)

typedef WCHAR REPORT[FIELD_COUNT][VALUE_CAPACITY];

typedef enum _REPORT_FORMAT
{
    FormatList,
    FormatTable,
    FormatCsv
} REPORT_FORMAT;

static BOOL
WriteText(HANDLE Output, PCWSTR Text, DWORD Length)
{
    DWORD Mode, Written;
    char Encoded[VALUE_CAPACITY * 4];
    UINT CodePage;
    INT Bytes;

    if (!Length)
        return TRUE;
    if (GetConsoleMode(Output, &Mode))
        return WriteConsoleW(Output, Text, Length, &Written, NULL) && Written == Length;

    CodePage = GetConsoleOutputCP();
    Bytes = WideCharToMultiByte(CodePage ? CodePage : CP_OEMCP, 0, Text, Length,
                                Encoded, sizeof(Encoded), NULL, NULL);
    return Bytes > 0 && WriteFile(Output, Encoded, Bytes, &Written, NULL) && Written == (DWORD)Bytes;
}

static BOOL
Put(HANDLE Output, PCWSTR Text)
{
    return WriteText(Output, Text, lstrlenW(Text));
}

static BOOL
PutResource(HANDLE Output, UINT Id)
{
    WCHAR Text[512];
    return LoadStringW(GetModuleHandleW(NULL), Id, Text, ARRAYSIZE(Text)) && Put(Output, Text);
}

static VOID
ReadRegistryString(PCWSTR Key, PCWSTR Name, PWSTR Value)
{
    DWORD Bytes = VALUE_CAPACITY * sizeof(WCHAR);
    RegGetValueW(HKEY_LOCAL_MACHINE, Key, Name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_ZEROONFAILURE,
                 NULL, Value, &Bytes);
}

static VOID
FormatLocalFileTime(ULONGLONG Ticks, PWSTR Value)
{
    ULARGE_INTEGER Integer;
    FILETIME Utc, Local;
    SYSTEMTIME Time;
    WCHAR Date[128], Clock[128];

    Integer.QuadPart = Ticks;
    Utc.dwLowDateTime = Integer.LowPart;
    Utc.dwHighDateTime = Integer.HighPart;
    if (FileTimeToLocalFileTime(&Utc, &Local) && FileTimeToSystemTime(&Local, &Time) &&
        GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &Time, NULL, Date, ARRAYSIZE(Date)) &&
        GetTimeFormatW(LOCALE_USER_DEFAULT, 0, &Time, NULL, Clock, ARRAYSIZE(Clock)))
    {
        StringCchPrintfW(Value, VALUE_CAPACITY, L"%ls, %ls", Date, Clock);
    }
}

static VOID
SetMegabytes(PWSTR Output, ULONGLONG Bytes)
{
    WCHAR Digits[32], Grouped[64], Decimal[8];

    StringCchPrintfW(Digits, ARRAYSIZE(Digits), L"%I64u", Bytes >> 20);
    if (GetNumberFormatW(LOCALE_USER_DEFAULT, 0, Digits, NULL, Grouped, ARRAYSIZE(Grouped)) &&
        GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SDECIMAL, Decimal, ARRAYSIZE(Decimal)))
    {
        PWSTR Fraction = wcsstr(Grouped, Decimal);
        if (Fraction && Decimal[0])
            *Fraction = 0;
        StringCchPrintfW(Output, VALUE_CAPACITY, L"%ls MB", Grouped);
        return;
    }

    StringCchPrintfW(Output, VALUE_CAPACITY, L"%ls MB", Digits);
}

static VOID
ReadMemory(REPORT Report)
{
    PERFORMANCE_INFORMATION Perf = {sizeof(Perf)};
    ULONGLONG Physical, PhysicalAvailable, CommitLimit, CommitInUse;

    if (GetPerformanceInfo(&Perf, sizeof(Perf)))
    {
        Physical = (ULONGLONG)Perf.PhysicalTotal * Perf.PageSize;
        PhysicalAvailable = (ULONGLONG)Perf.PhysicalAvailable * Perf.PageSize;
        CommitLimit = (ULONGLONG)Perf.CommitLimit * Perf.PageSize;
        CommitInUse = (ULONGLONG)Perf.CommitTotal * Perf.PageSize;
    }
    else
    {
        MEMORYSTATUSEX Memory = {sizeof(Memory)};
        if (!GlobalMemoryStatusEx(&Memory))
            return;
        Physical = Memory.ullTotalPhys;
        PhysicalAvailable = Memory.ullAvailPhys;
        CommitLimit = Memory.ullTotalPageFile;
        CommitInUse = CommitLimit >= Memory.ullAvailPageFile ? CommitLimit - Memory.ullAvailPageFile : 0;
    }

    SetMegabytes(Report[IDS_PHYSICAL_TOTAL - IDS_HOST_NAME], Physical);
    SetMegabytes(Report[IDS_PHYSICAL_AVAILABLE - IDS_HOST_NAME], PhysicalAvailable);
    SetMegabytes(Report[IDS_COMMIT_LIMIT - IDS_HOST_NAME], CommitLimit);
    SetMegabytes(Report[IDS_COMMIT_AVAILABLE - IDS_HOST_NAME],
                 CommitLimit >= CommitInUse ? CommitLimit - CommitInUse : 0);
    SetMegabytes(Report[IDS_COMMIT_IN_USE - IDS_HOST_NAME], CommitInUse);
}

static VOID
AppendValue(PWSTR Value, PCWSTR Added)
{
    size_t Length = wcslen(Value), Count = wcslen(Added);
    if (Count + (Length ? 2 : 0) >= VALUE_CAPACITY - Length)
        return;
    if (Length)
        StringCchCatW(Value, VALUE_CAPACITY, L"; ");
    StringCchCatW(Value, VALUE_CAPACITY, Added);
}

static VOID
ReadPageFiles(PWSTR Value)
{
    static const WCHAR Key[] = L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management";
    DWORD Bytes = 0;
    HKEY Memory;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Key, 0, KEY_QUERY_VALUE, &Memory) != ERROR_SUCCESS)
        return;
    LONG Error = RegGetValueW(Memory, NULL, L"PagingFiles", RRF_RT_REG_MULTI_SZ, NULL, NULL, &Bytes);
    if (Error == ERROR_SUCCESS && Bytes >= 2 * sizeof(WCHAR))
    {
        PWSTR Files = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Bytes);
        if (Files)
        {
            Error = RegGetValueW(Memory, NULL, L"PagingFiles", RRF_RT_REG_MULTI_SZ, NULL, Files, &Bytes);
            if (Error == ERROR_SUCCESS)
            {
                PCWSTR End = Files + Bytes / sizeof(WCHAR);
                for (PCWSTR File = Files; File < End && *File;)
                {
                    size_t Length = wcsnlen(File, End - File);
                    if (File + Length == End)
                        break;
                    AppendValue(Value, File);
                    File += Length + 1;
                }
            }
            HeapFree(GetProcessHeap(), 0, Files);
        }
    }
    RegCloseKey(Memory);
}

static VOID
AppendNumberedValue(PWSTR Value, DWORD Index, PCWSTR Name, REPORT_FORMAT Format)
{
    size_t Length = wcslen(Value);
    PCWSTR Separator = Format == FormatList ? L"\r\n                            " : L"; ";

    StringCchPrintfW(Value + Length, VALUE_CAPACITY - Length, L"%ls[%02lu]: %ls", Separator, Index, Name);
}

static PCWSTR
ArchitectureName(WORD Architecture)
{
    switch (Architecture)
    {
        case PROCESSOR_ARCHITECTURE_INTEL: return L"x86-based PC";
        case PROCESSOR_ARCHITECTURE_AMD64: return L"x64-based PC";
        case PROCESSOR_ARCHITECTURE_ARM: return L"ARM-based PC";
        case PROCESSOR_ARCHITECTURE_ARM64: return L"ARM64-based PC";
        default: return NULL;
    }
}

static VOID
AppendProcessor(PWSTR Value, DWORD Index, DWORD Logical, REPORT_FORMAT Format, const SYSTEM_INFO *System)
{
    WCHAR Key[96], Name[VALUE_CAPACITY];

    StringCchPrintfW(Key, ARRAYSIZE(Key), L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\%lu", Logical);
    ReadRegistryString(Key, L"Identifier", Name);
    if (!Name[0])
        ReadRegistryString(Key, L"ProcessorNameString", Name);
    if (!Name[0])
    {
        PCWSTR Architecture = ArchitectureName(System->wProcessorArchitecture);
        if (Architecture)
            StringCchPrintfW(Name, ARRAYSIZE(Name), L"%ls, processor level %u revision %04x", Architecture,
                             (unsigned)System->wProcessorLevel, (unsigned)System->wProcessorRevision);
        else
            LoadStringW(GetModuleHandleW(NULL), IDS_NOT_AVAILABLE, Name, ARRAYSIZE(Name));
    }
    AppendNumberedValue(Value, Index, Name, Format);
}

static VOID
ReadProcessors(PWSTR Value, REPORT_FORMAT Format, const SYSTEM_INFO *System)
{
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX Records = NULL;
    DWORD Bytes = 0, Count = 0;
    WCHAR Details[VALUE_CAPACITY] = L"";

    if (!GetLogicalProcessorInformationEx(RelationProcessorPackage, NULL, &Bytes) &&
        GetLastError() == ERROR_INSUFFICIENT_BUFFER && Bytes)
        Records = HeapAlloc(GetProcessHeap(), 0, Bytes);

    if (Records && GetLogicalProcessorInformationEx(RelationProcessorPackage, Records, &Bytes))
    {
        DWORD Header = FIELD_OFFSET(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, Processor);
        for (DWORD Offset = 0; Bytes - Offset >= Header;)
        {
            PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX Record = (void *)((PBYTE)Records + Offset);
            DWORD Logical = 0;
            if (Record->Size < Header || Record->Size > Bytes - Offset)
                break;
            Offset += Record->Size;
            if (Record->Relationship != RelationProcessorPackage ||
                Record->Size < FIELD_OFFSET(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, Processor.GroupMask[1]) ||
                !Record->Processor.GroupCount)
                continue;
            const GROUP_AFFINITY *Group = &Record->Processor.GroupMask[0];
            KAFFINITY Mask = Group->Mask;
            for (WORD GroupIndex = 0; GroupIndex < Group->Group; ++GroupIndex)
                Logical += GetActiveProcessorCount(GroupIndex);
            while (Mask && !(Mask & 1))
            {
                ++Logical;
                Mask >>= 1;
            }
            AppendProcessor(Details, ++Count, Logical, Format, System);
        }
    }

    if (Records)
        HeapFree(GetProcessHeap(), 0, Records);
    if (!Count)
        AppendProcessor(Details, ++Count, 0, Format, System);
    StringCchPrintfW(Value, VALUE_CAPACITY, L"%lu Processor(s) Installed.%ls", Count, Details);
}

static VOID
ReadAdapters(PWSTR Value, REPORT_FORMAT Format)
{
    ULONG Size = 16384, Count = 0;
    WCHAR Details[VALUE_CAPACITY] = L"";
    IP_ADAPTER_ADDRESSES *Adapters = NULL;
    ULONG Error = ERROR_BUFFER_OVERFLOW;
    for (INT Attempt = 0; Attempt < 3 && Error == ERROR_BUFFER_OVERFLOW; ++Attempt)
    {
        Adapters = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Adapters)
            break;
        Error = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                    GAA_FLAG_SKIP_DNS_SERVER, NULL, Adapters, &Size);
        if (Error == NO_ERROR)
            break;
        HeapFree(GetProcessHeap(), 0, Adapters);
        Adapters = NULL;
    }
    if (Adapters)
    {
        for (const IP_ADAPTER_ADDRESSES *Adapter = Adapters; Adapter; Adapter = Adapter->Next)
        {
            if (Adapter->IfType != IF_TYPE_SOFTWARE_LOOPBACK && Adapter->FriendlyName)
                AppendNumberedValue(Details, ++Count, Adapter->FriendlyName, Format);
        }
        HeapFree(GetProcessHeap(), 0, Adapters);
    }
    StringCchPrintfW(Value, VALUE_CAPACITY, L"%lu NIC(s) Installed.%ls", Count, Details);
}

static VOID
ReadReport(REPORT Report, REPORT_FORMAT Format)
{
    static const WCHAR VersionKey[] = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    static const WCHAR BiosKey[] = L"HARDWARE\\DESCRIPTION\\System\\BIOS";
    OSVERSIONINFOW Version = {sizeof(Version)};
    SYSTEM_INFO System;
    TIME_ZONE_INFORMATION Zone;
    FILETIME Now;
    DWORD Size = VALUE_CAPACITY, InstallDate;
    ULONGLONG NowTicks, Uptime;
    PCWSTR Architecture;

    GetComputerNameW(Report[IDS_HOST_NAME - IDS_HOST_NAME], &Size);
    ReadRegistryString(VersionKey, L"ProductName", Report[IDS_OS_NAME - IDS_HOST_NAME]);
    if (RtlGetVersion(&Version) == 0)
    {
        if (!Version.szCSDVersion[0])
            LoadStringW(GetModuleHandleW(NULL), IDS_NOT_AVAILABLE, Version.szCSDVersion, ARRAYSIZE(Version.szCSDVersion));
        StringCchPrintfW(Report[IDS_OS_VERSION - IDS_HOST_NAME], VALUE_CAPACITY, L"%lu.%lu.%lu %ls Build %lu",
                         Version.dwMajorVersion, Version.dwMinorVersion, Version.dwBuildNumber,
                         Version.szCSDVersion, Version.dwBuildNumber);
    }
    ReadRegistryString(VersionKey, L"RegisteredOwner", Report[IDS_REGISTERED_OWNER - IDS_HOST_NAME]);
    ReadRegistryString(VersionKey, L"RegisteredOrganization", Report[IDS_ORGANIZATION - IDS_HOST_NAME]);
    ReadRegistryString(VersionKey, L"ProductId", Report[IDS_PRODUCT_ID - IDS_HOST_NAME]);

    Size = sizeof(InstallDate);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, VersionKey, L"InstallDate", RRF_RT_REG_DWORD,
                     NULL, &InstallDate, &Size) == ERROR_SUCCESS)
    {
        FormatLocalFileTime(((ULONGLONG)InstallDate + 11644473600ULL) * 10000000,
                     Report[IDS_INSTALL_DATE - IDS_HOST_NAME]);
    }
    GetSystemTimeAsFileTime(&Now);
    NowTicks = ((ULONGLONG)Now.dwHighDateTime << 32) | Now.dwLowDateTime;
    Uptime = GetTickCount64() * 10000;
    if (NowTicks >= Uptime)
        FormatLocalFileTime(NowTicks - Uptime, Report[IDS_BOOT_TIME - IDS_HOST_NAME]);

    ReadRegistryString(BiosKey, L"SystemManufacturer", Report[IDS_SYSTEM_VENDOR - IDS_HOST_NAME]);
    ReadRegistryString(BiosKey, L"SystemProductName", Report[IDS_SYSTEM_MODEL - IDS_HOST_NAME]);
    ReadRegistryString(BiosKey, L"BIOSVersion", Report[IDS_BIOS_VERSION - IDS_HOST_NAME]);
    GetNativeSystemInfo(&System);
    Architecture = ArchitectureName(System.wProcessorArchitecture);
    if (Architecture)
        StringCchCopyW(Report[IDS_SYSTEM_TYPE - IDS_HOST_NAME], VALUE_CAPACITY, Architecture);
    ReadProcessors(Report[IDS_PROCESSORS - IDS_HOST_NAME], Format, &System);

    GetSystemWindowsDirectoryW(Report[IDS_WINDOWS_DIRECTORY - IDS_HOST_NAME], VALUE_CAPACITY);
    GetSystemDirectoryW(Report[IDS_SYSTEM_DIRECTORY - IDS_HOST_NAME], VALUE_CAPACITY);
    GetSystemDefaultLocaleName(Report[IDS_SYSTEM_LOCALE - IDS_HOST_NAME], VALUE_CAPACITY);
    LCIDToLocaleName(MAKELCID(LOWORD(GetKeyboardLayout(0)), SORT_DEFAULT),
                     Report[IDS_INPUT_LOCALE - IDS_HOST_NAME], VALUE_CAPACITY, 0);
    if (GetTimeZoneInformation(&Zone) != TIME_ZONE_ID_INVALID)
        StringCchCopyW(Report[IDS_TIME_ZONE - IDS_HOST_NAME], VALUE_CAPACITY, Zone.StandardName);

    ReadMemory(Report);
    ReadPageFiles(Report[IDS_PAGE_FILES - IDS_HOST_NAME]);
    ReadAdapters(Report[IDS_NETWORK_ADAPTERS - IDS_HOST_NAME], Format);
}

static BOOL
PutCsvField(HANDLE Output, PCWSTR Text)
{
    BOOL Success = Put(Output, L"\"");
    for (PCWSTR From = Text, End = Text; Success; ++End)
    {
        if (*End == L'"' || !*End)
        {
            Success = WriteText(Output, From, End - From);
            if (!*End)
                return Success && Put(Output, L"\"");
            Success = Success && Put(Output, L"\"\"");
            From = End + 1;
        }
    }
    return FALSE;
}

static BOOL
PutPadded(HANDLE Output, PCWSTR Text, WCHAR Padding, size_t Width)
{
    WCHAR Pad[64];
    size_t Length = wcslen(Text);
    if (!WriteText(Output, Text, Length))
        return FALSE;
    for (size_t i = 0; i < ARRAYSIZE(Pad); ++i)
        Pad[i] = Padding;
    while (Width > Length)
    {
        DWORD Count = min(Width - Length, ARRAYSIZE(Pad));
        if (!WriteText(Output, Pad, Count))
            return FALSE;
        Length += Count;
    }
    return TRUE;
}

static BOOL
PrintReport(HANDLE Output, REPORT Report, REPORT_FORMAT Format, BOOL NoHeader)
{
    WCHAR Labels[FIELD_COUNT][48], Missing[32];
    BOOL Success = TRUE;
    HMODULE Module = GetModuleHandleW(NULL);

    if (!LoadStringW(Module, IDS_NOT_AVAILABLE, Missing, ARRAYSIZE(Missing)))
        return FALSE;
    for (UINT i = 0; i < FIELD_COUNT; ++i)
    {
        if (!LoadStringW(Module, IDS_HOST_NAME + i, Labels[i], ARRAYSIZE(Labels[i])))
            return FALSE;
        if (!Report[i][0])
            StringCchCopyW(Report[i], VALUE_CAPACITY, Missing);
    }

    if (Format == FormatList)
    {
        for (UINT i = 0; i < FIELD_COUNT && Success; ++i)
        {
            size_t LabelLength = wcslen(Labels[i]);
            size_t Padding = LabelLength < 27 ? 27 - LabelLength : 1;
            Success = Put(Output, Labels[i]) && Put(Output, L":") &&
                      PutPadded(Output, L"", L' ', Padding) && Put(Output, Report[i]) &&
                      Put(Output, L"\r\n");
        }
        return Success;
    }

    UINT Rows = Format == FormatTable ? 3 : 2;
    for (UINT Row = NoHeader ? Rows - 1 : 0; Row < Rows && Success; ++Row)
    {
        for (UINT i = 0; i < FIELD_COUNT && Success; ++i)
        {
            if (Format == FormatCsv)
                Success = (!i || Put(Output, L",")) && PutCsvField(Output, Row ? Report[i] : Labels[i]);
            else
            {
                size_t LabelLength = wcslen(Labels[i]), ValueLength = wcslen(Report[i]);
                size_t Width = max(LabelLength, ValueLength);
                PCWSTR Text = Row == 0 ? Labels[i] : Row == 1 ? L"" : Report[i];
                Success = (!i || Put(Output, L" ")) && PutPadded(Output, Text, Row == 1 ? L'=' : L' ', Width);
            }
        }
        Success = Success && Put(Output, L"\r\n");
    }
    return Success;
}

static INT
SyntaxError(UINT Id, PCWSTR Value)
{
    HANDLE Error = GetStdHandle(STD_ERROR_HANDLE);

    if (Value)
    {
        WCHAR Format[128], Message[VALUE_CAPACITY];
        if (LoadStringW(GetModuleHandleW(NULL), Id, Format, ARRAYSIZE(Format)) &&
            SUCCEEDED(StringCchPrintfW(Message, ARRAYSIZE(Message), Format, Value)))
            Put(Error, Message);
        else
            PutResource(Error, IDS_BAD_ARGUMENT);
    }
    else
        PutResource(Error, Id);
    PutResource(Error, IDS_USAGE_HINT);
    return 1;
}

int wmain(int Argc, WCHAR *Argv[])
{
    REPORT_FORMAT Format = FormatList;
    BOOL FormatPresent = FALSE, NoHeader = FALSE;
    HANDLE Output = GetStdHandle(STD_OUTPUT_HANDLE);

    if (Argc == 2 && !lstrcmpW(Argv[1], L"/?"))
        return PutResource(Output, IDS_USAGE) ? 0 : 1;

    /* TODO: remote /S /U /P */
    for (INT i = 1; i < Argc; ++i)
    {
        if (!lstrcmpiW(Argv[i], L"/NH") && !NoHeader)
        {
            NoHeader = TRUE;
        }
        else if (!lstrcmpiW(Argv[i], L"/FO") && !FormatPresent)
        {
            if (++i == Argc)
                return SyntaxError(IDS_BAD_ARGUMENT, NULL);
            FormatPresent = TRUE;
            if (!lstrcmpiW(Argv[i], L"TABLE"))
                Format = FormatTable;
            else if (!lstrcmpiW(Argv[i], L"CSV"))
                Format = FormatCsv;
            else if (lstrcmpiW(Argv[i], L"LIST"))
                return SyntaxError(IDS_BAD_FORMAT, Argv[i]);
        }
        else
        {
            return SyntaxError(IDS_BAD_ARGUMENT, NULL);
        }
    }

    if (Format == FormatList && NoHeader)
        return SyntaxError(IDS_LIST_HEADER, NULL);

    REPORT Report = {0};
    ReadReport(Report, Format);
    return PrintReport(Output, Report, Format, NoHeader) ? 0 : 1;

}
