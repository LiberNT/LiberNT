/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the properties of Win32_Process and the times WMI reports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"
#include <psapi.h>

static
IWbemClassObject *
GetInstance(IWbemServices *Services, const WCHAR *Query)
{
    BSTR Language = SysAllocString(L"WQL"), Text = SysAllocString(Query);
    IWbemClassObject *Object = NULL;
    IEnumWbemClassObject *Enum = NULL;
    ULONG Count = 0;
    HRESULT hr;

    hr = IWbemServices_ExecQuery(Services, Language, Text, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                                 NULL, &Enum);
    ok(hr == S_OK, "%ls: ExecQuery returned 0x%08lx\n", Query, hr);
    if (SUCCEEDED(hr))
    {
        hr = IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Count);
        ok(hr == S_OK, "%ls: Next returned 0x%08lx\n", Query, hr);
        IEnumWbemClassObject_Release(Enum);
    }
    SysFreeString(Language);
    SysFreeString(Text);
    return Object;
}

static
void
GetText(IWbemClassObject *Object, const WCHAR *Name, CIMTYPE Type, WCHAR *Text, ULONG Length)
{
    VARIANT Value, String;
    CIMTYPE Actual = 0;
    HRESULT hr;

    Text[0] = UNICODE_NULL;
    VariantInit(&Value);
    VariantInit(&String);
    hr = IWbemClassObject_Get(Object, Name, 0, &Value, &Actual, NULL);
    ok(hr == S_OK, "%ls: Get returned 0x%08lx\n", Name, hr);
    if (FAILED(hr))
        return;
    ok(Actual == Type, "%ls: type is %ld, expected %ld\n", Name, Actual, Type);
    if (V_VT(&Value) == VT_NULL)
        lstrcpynW(Text, L"(null)", Length);
    else if (SUCCEEDED(VariantChangeType(&String, &Value, 0, Type == CIM_UINT32 ? VT_UI4 : VT_BSTR)))
    {
        if (Type == CIM_UINT32)
            _snwprintf(Text, Length, L"%lu", V_UI4(&String));
        else
            lstrcpynW(Text, V_BSTR(&String), Length);
    }
    VariantClear(&String);
    VariantClear(&Value);
}

static
void
CheckText(IWbemClassObject *Object, const WCHAR *Name, CIMTYPE Type, const WCHAR *Expected)
{
    WCHAR Text[MAX_PATH];

    GetText(Object, Name, Type, Text, ARRAYSIZE(Text));
    ok(!wcscmp(Text, Expected), "%ls is '%ls', expected '%ls'\n", Name, Text, Expected);
}

static
void
CheckNumber(IWbemClassObject *Object, const WCHAR *Name, CIMTYPE Type, ULONGLONG Expected)
{
    WCHAR Text[32];

    _snwprintf(Text, ARRAYSIZE(Text), L"%I64u", Expected);
    CheckText(Object, Name, Type, Text);
}

static
ULONGLONG
ParseTime(const WCHAR *Text, LONG *Offset)
{
    ULARGE_INTEGER Time;
    SYSTEMTIME Fields = { 0 };
    ULONG Micro = 0;
    FILETIME File;
    WCHAR Sign = 0;
    int Count;

    ok(wcslen(Text) == 25, "'%ls' has %u characters\n", Text, (UINT)wcslen(Text));
    Count = swscanf(Text, L"%4hu%2hu%2hu%2hu%2hu%2hu.%6lu%c%3ld", &Fields.wYear, &Fields.wMonth, &Fields.wDay,
                    &Fields.wHour, &Fields.wMinute, &Fields.wSecond, &Micro, &Sign, Offset);
    ok(Count == 9, "'%ls' has %d fields\n", Text, Count);
    if (Count != 9 || !SystemTimeToFileTime(&Fields, &File))
        return 0;
    if (Sign == L'-')
        *Offset = -*Offset;
    Time.u.LowPart = File.dwLowDateTime;
    Time.u.HighPart = File.dwHighDateTime;
    return Time.QuadPart + Micro * 10 - *Offset * 600000000LL;
}

static
ULONGLONG
Quad(const FILETIME *File)
{
    return ((ULONGLONG)File->dwHighDateTime << 32) | File->dwLowDateTime;
}

static
ULONGLONG
RoundUp(SIZE_T Bytes)
{
    return (Bytes + 1023) / 1024;
}

static
void
CheckCommon(IWbemServices *Services, IWbemClassObject *Object)
{
    WCHAR Expected[MAX_PATH];
    IWbemClassObject *System;
    DWORD Length = ARRAYSIZE(Expected);

    CheckText(Object, L"CreationClassName", CIM_STRING, L"Win32_Process");
    CheckText(Object, L"CSCreationClassName", CIM_STRING, L"Win32_ComputerSystem");
    CheckText(Object, L"OSCreationClassName", CIM_STRING, L"Win32_OperatingSystem");
    CheckText(Object, L"ExecutionState", CIM_UINT16, L"(null)");
    CheckText(Object, L"InstallDate", CIM_DATETIME, L"(null)");
    CheckText(Object, L"Status", CIM_STRING, L"(null)");
    CheckText(Object, L"TerminationDate", CIM_DATETIME, L"(null)");
    ok(GetComputerNameW(Expected, &Length), "GetComputerNameW failed, error %lu\n", GetLastError());
    CheckText(Object, L"CSName", CIM_STRING, Expected);
    if (!(System = GetInstance(Services, L"SELECT Name, Version FROM Win32_OperatingSystem")))
        return;
    GetText(System, L"Name", CIM_STRING, Expected, ARRAYSIZE(Expected));
    CheckText(Object, L"OSName", CIM_STRING, Expected);
    GetText(System, L"Version", CIM_STRING, Expected, ARRAYSIZE(Expected));
    CheckText(Object, L"WindowsVersion", CIM_STRING, Expected);
    IWbemClassObject_Release(System);
}

static
void
CheckMeasurements(IWbemClassObject *Object, HANDLE Process)
{
    PROCESS_MEMORY_COUNTERS_EX Memory = { sizeof(Memory) };
    FILETIME Creation, Exit, Kernel, User;
    SIZE_T Minimum = 0, Maximum = 0;
    DWORD Handles = 0;
    IO_COUNTERS Io;
    WCHAR Text[32];
    LONG Offset = 0;
    ULONGLONG Time;

    ok(GetProcessTimes(Process, &Creation, &Exit, &Kernel, &User), "No times, error %lu\n", GetLastError());
    GetText(Object, L"CreationDate", CIM_DATETIME, Text, ARRAYSIZE(Text));
    Time = ParseTime(Text, &Offset);
    ok(Time == Quad(&Creation) / 10 * 10, "CreationDate is %I64u, expected %I64u\n", Time, Quad(&Creation));
    CheckNumber(Object, L"KernelModeTime", CIM_UINT64, Quad(&Kernel));
    CheckNumber(Object, L"UserModeTime", CIM_UINT64, Quad(&User));
    ok(GetProcessMemoryInfo(Process, (PROCESS_MEMORY_COUNTERS *)&Memory, sizeof(Memory)),
       "No memory counters, error %lu\n", GetLastError());
    CheckNumber(Object, L"PageFaults", CIM_UINT32, Memory.PageFaultCount);
    CheckNumber(Object, L"PageFileUsage", CIM_UINT32, Memory.PagefileUsage / 1024);
    CheckNumber(Object, L"PeakPageFileUsage", CIM_UINT32, Memory.PeakPagefileUsage / 1024);
    CheckNumber(Object, L"PrivatePageCount", CIM_UINT64, Memory.PrivateUsage);
    CheckNumber(Object, L"PeakWorkingSetSize", CIM_UINT32, Memory.PeakWorkingSetSize / 1024);
    CheckNumber(Object, L"QuotaPagedPoolUsage", CIM_UINT32, RoundUp(Memory.QuotaPagedPoolUsage));
    CheckNumber(Object, L"QuotaPeakPagedPoolUsage", CIM_UINT32, RoundUp(Memory.QuotaPeakPagedPoolUsage));
    CheckNumber(Object, L"QuotaNonPagedPoolUsage", CIM_UINT32, RoundUp(Memory.QuotaNonPagedPoolUsage));
    CheckNumber(Object, L"QuotaPeakNonPagedPoolUsage", CIM_UINT32, RoundUp(Memory.QuotaPeakNonPagedPoolUsage));
    ok(GetProcessWorkingSetSize(Process, &Minimum, &Maximum), "No limits, error %lu\n", GetLastError());
    CheckNumber(Object, L"MinimumWorkingSetSize", CIM_UINT32, Minimum / 1024);
    CheckNumber(Object, L"MaximumWorkingSetSize", CIM_UINT32, Maximum / 1024);
    ok(GetProcessHandleCount(Process, &Handles), "No handle count, error %lu\n", GetLastError());
    CheckNumber(Object, L"HandleCount", CIM_UINT32, Handles);
    ok(GetProcessIoCounters(Process, &Io), "No transfer counters, error %lu\n", GetLastError());
    CheckNumber(Object, L"ReadOperationCount", CIM_UINT64, Io.ReadOperationCount);
    CheckNumber(Object, L"WriteOperationCount", CIM_UINT64, Io.WriteOperationCount);
    CheckNumber(Object, L"OtherOperationCount", CIM_UINT64, Io.OtherOperationCount);
    CheckNumber(Object, L"ReadTransferCount", CIM_UINT64, Io.ReadTransferCount);
    CheckNumber(Object, L"WriteTransferCount", CIM_UINT64, Io.WriteTransferCount);
    CheckNumber(Object, L"OtherTransferCount", CIM_UINT64, Io.OtherTransferCount);
}

static
void
TestChild(IWbemServices *Services)
{
    WCHAR Command[] = L"cmd.exe /k", Path[MAX_PATH], Query[96], Text[32];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Child;
    IWbemClassObject *Object;
    DWORD Session = 0;

    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE,
                        CREATE_SUSPENDED | CREATE_NEW_CONSOLE | HIGH_PRIORITY_CLASS, NULL, NULL, &Startup, &Child))
    {
        ok(0, "CreateProcessW failed, error %lu\n", GetLastError());
        return;
    }
    _snwprintf(Query, ARRAYSIZE(Query), L"SELECT * FROM Win32_Process WHERE ProcessId = %lu", Child.dwProcessId);
    if ((Object = GetInstance(Services, Query)))
    {
        CheckCommon(Services, Object);
        CheckMeasurements(Object, Child.hProcess);
        CheckText(Object, L"Name", CIM_STRING, L"cmd.exe");
        CheckText(Object, L"Caption", CIM_STRING, L"cmd.exe");
        CheckText(Object, L"Description", CIM_STRING, L"cmd.exe");
        CheckText(Object, L"CommandLine", CIM_STRING, Command);
        CheckNumber(Object, L"ProcessId", CIM_UINT32, Child.dwProcessId);
        CheckNumber(Object, L"Handle", CIM_STRING, Child.dwProcessId);
        CheckNumber(Object, L"ParentProcessId", CIM_UINT32, GetCurrentProcessId());
        CheckNumber(Object, L"Priority", CIM_UINT32, 13);
        CheckNumber(Object, L"ThreadCount", CIM_UINT32, 1);
        ok(ProcessIdToSessionId(Child.dwProcessId, &Session), "No session, error %lu\n", GetLastError());
        CheckNumber(Object, L"SessionId", CIM_UINT32, Session);
        GetText(Object, L"VirtualSize", CIM_UINT64, Text, ARRAYSIZE(Text));
        ok(_wcstoui64(Text, NULL, 10) != 0, "VirtualSize is '%ls'\n", Text);
        GetText(Object, L"PeakVirtualSize", CIM_UINT64, Path, ARRAYSIZE(Path));
        ok(_wcstoui64(Path, NULL, 10) >= _wcstoui64(Text, NULL, 10), "PeakVirtualSize is '%ls'\n", Path);
        GetText(Object, L"WorkingSetSize", CIM_UINT64, Text, ARRAYSIZE(Text));
        ok(_wcstoui64(Text, NULL, 10) != 0, "WorkingSetSize is '%ls'\n", Text);
        IWbemClassObject_Release(Object);
    }
    TerminateProcess(Child.hProcess, 0);
    CloseHandle(Child.hThread);
    CloseHandle(Child.hProcess);
}

static
void
TestSystem(IWbemServices *Services, DWORD Id, const WCHAR *Name)
{
    WCHAR Query[96], Text[32];
    IWbemClassObject *Object;
    LONG Offset = 0;

    _snwprintf(Query, ARRAYSIZE(Query), L"SELECT * FROM Win32_Process WHERE ProcessId = %lu", Id);
    if (!(Object = GetInstance(Services, Query)))
        return;
    winetest_push_context("%ls", Name);
    CheckCommon(Services, Object);
    CheckText(Object, L"Name", CIM_STRING, Name);
    CheckText(Object, L"Caption", CIM_STRING, Name);
    CheckText(Object, L"Description", CIM_STRING, Name);
    CheckText(Object, L"CommandLine", CIM_STRING, L"(null)");
    CheckText(Object, L"ExecutablePath", CIM_STRING, L"(null)");
    CheckText(Object, L"MinimumWorkingSetSize", CIM_UINT32, L"(null)");
    CheckText(Object, L"MaximumWorkingSetSize", CIM_UINT32, L"(null)");
    CheckNumber(Object, L"SessionId", CIM_UINT32, 0);
    CheckNumber(Object, L"ParentProcessId", CIM_UINT32, 0);
    CheckNumber(Object, L"Priority", CIM_UINT32, Id ? 8 : 0);
    GetText(Object, L"CreationDate", CIM_DATETIME, Text, ARRAYSIZE(Text));
    ok(ParseTime(Text, &Offset) != 0, "CreationDate is '%ls'\n", Text);
    winetest_pop_context();
    IWbemClassObject_Release(Object);
}

static
void
TestSelf(IWbemServices *Services)
{
    WCHAR Expected[MAX_PATH], Actual[MAX_PATH], Query[96];
    IWbemClassObject *Object;

    _snwprintf(Query, ARRAYSIZE(Query), L"SELECT * FROM Win32_Process WHERE ProcessId = %lu", GetCurrentProcessId());
    if (!(Object = GetInstance(Services, Query)))
        return;
    ok(GetModuleFileNameW(NULL, Expected, ARRAYSIZE(Expected)), "No file name, error %lu\n", GetLastError());
    GetText(Object, L"ExecutablePath", CIM_STRING, Actual, ARRAYSIZE(Actual));
    ok(!_wcsicmp(Actual, Expected), "ExecutablePath is '%ls', expected '%ls'\n", Actual, Expected);
    IWbemClassObject_Release(Object);
}

static
void
TestLocalTime(IWbemServices *Services)
{
    TIME_ZONE_INFORMATION Zone;
    IWbemClassObject *Object;
    ULONGLONG Before, Time;
    LONG Offset = 1000;
    FILETIME Now;
    WCHAR Text[32];
    DWORD Season;

    Season = GetTimeZoneInformation(&Zone);
    Zone.Bias += Season == TIME_ZONE_ID_DAYLIGHT ? Zone.DaylightBias :
                 Season == TIME_ZONE_ID_STANDARD ? Zone.StandardBias : 0;
    GetSystemTimeAsFileTime(&Now);
    Before = Quad(&Now) / 10000 * 10000;
    if (!(Object = GetInstance(Services, L"SELECT LocalDateTime FROM Win32_OperatingSystem")))
        return;
    GetSystemTimeAsFileTime(&Now);
    GetText(Object, L"LocalDateTime", CIM_DATETIME, Text, ARRAYSIZE(Text));
    Time = ParseTime(Text, &Offset);
    ok(Offset == -Zone.Bias, "'%ls': offset is %ld, expected %ld\n", Text, Offset, -Zone.Bias);
    ok(Time >= Before && Time <= Quad(&Now), "'%ls' is outside of the query\n", Text);
    IWbemClassObject_Release(Object);
}

START_TEST(ProcessProperty)
{
    IWbemServices *Services;
    HRESULT hr;

    hr = WmiInitialize();
    ok(hr == S_OK, "WmiInitialize returned 0x%08lx\n", hr);
    Services = WmiConnect(L"root\\cimv2", &hr);
    if (!Services)
    {
        skip("root\\cimv2 is not available, 0x%08lx\n", hr);
        return;
    }
    TestChild(Services);
    TestSelf(Services);
    TestSystem(Services, 0, L"System Idle Process");
    TestSystem(Services, 4, L"System");
    TestLocalTime(Services);
    IWbemServices_Release(Services);
}
