/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for PdhExpandWildCardPathA/W
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <pdh.h>
#include <pdhmsg.h>

static WCHAR Machine[MAX_COMPUTERNAME_LENGTH + 3];
static WCHAR Counters[8192], Instances[8192], Expanded[65536], Expected[65536];

static SIZE_T Append(WCHAR *List, SIZE_T Used, PCWSTR Object, PCWSTR Instance, PCWSTR Counter)
{
    if (Instance)
        _snwprintf(List + Used, 4096, L"%s\\%s(%s)\\%s", Machine, Object, Instance, Counter);
    else
        _snwprintf(List + Used, 4096, L"%s\\%s\\%s", Machine, Object, Counter);
    return Used + wcslen(List + Used) + 1;
}

static VOID CheckExpansion(PCWSTR Path, DWORD Flags, PCWSTR Object, PCWSTR InstancePrefix, PCWSTR Counter)
{
    SIZE_T Used = 0;
    DWORD Size = 0, Full;
    PCWSTR Instance, Name;
    PDH_STATUS Status;

    for (Instance = InstancePrefix ? Instances : L""; ; Instance += wcslen(Instance) + 1)
    {
        if (InstancePrefix && !*Instance)
            break;
        if (InstancePrefix && wcsncmp(Instance, InstancePrefix, wcslen(InstancePrefix)) &&
            wcscmp(InstancePrefix, L"*"))
            continue;
        if (!Counter)
        {
            for (Name = Counters; *Name; Name += wcslen(Name) + 1)
                Used = Append(Expected, Used, Object, InstancePrefix ? Instance : NULL, Name);
        }
        else
        {
            Used = Append(Expected, Used, Object, InstancePrefix ? Instance : NULL, Counter);
        }
        if (!InstancePrefix)
            break;
    }
    Expected[Used++] = 0;
    Status = PdhExpandWildCardPathW(NULL, Path, NULL, &Size, Flags);
    ok(Status == PDH_MORE_DATA && Size == Used, "%ls: size %lx %lu, %Iu expected\n", Path, Status, Size, (UINT_PTR)Used);
    Full = ARRAYSIZE(Expanded);
    Status = PdhExpandWildCardPathW(NULL, Path, Expanded, &Full, Flags);
    ok(Status == ERROR_SUCCESS && Full == Used && !memcmp(Expanded, Expected, Used * sizeof(WCHAR)),
       "%ls: %lx %lu [%ls]\n", Path, Status, Full, Expanded);
}

static VOID CheckError(PCWSTR Source, PCWSTR Path, PDH_STATUS Expected)
{
    DWORD Size = ARRAYSIZE(Expanded);

    ok(PdhExpandWildCardPathW(Source, Path, Expanded, &Size, 0) == Expected, "%ls: not %lx\n", Path ? Path : L"(null)",
       Expected);
}

START_TEST(ExpandPath)
{
    DWORD Length = ARRAYSIZE(Machine) - 2, CountersLength = ARRAYSIZE(Counters), InstancesLength = ARRAYSIZE(Instances);
    DWORD Size;
    char Ansi[256];

    Machine[0] = Machine[1] = L'\\';
    GetComputerNameW(Machine + 2, &Length);
    ok(PdhEnumObjectItemsW(NULL, NULL, L"Processor", Counters, &CountersLength, Instances, &InstancesLength,
                           PERF_DETAIL_WIZARD, 0) == ERROR_SUCCESS, "Processor items\n");

    CheckExpansion(L"\\Processor(*)\\% Processor Time", 0, L"Processor", L"*", L"% Processor Time");
    CheckExpansion(L"\\Processor(_Total)\\% Processor Time", 0, L"Processor", L"_Total", L"% Processor Time");
    CheckExpansion(L"\\Processor(_Total)\\*", 0, L"Processor", L"_Total", NULL);
    CheckExpansion(L"\\Processor(*)\\*", 0, L"Processor", L"*", NULL);
    CheckExpansion(L"\\Processor(_T*)\\% Processor Time", 0, L"Processor", L"_Total", L"% Processor Time");
    Size = 77;
    ok(PdhExpandWildCardPathW(NULL, L"\\Processor(LiberNTNo*)\\% Processor Time", NULL, &Size, 0) ==
       PDH_INVALID_ARGUMENT && Size == 77, "no buffer with a size %lu\n", Size);
    Size = 0;
    ok(PdhExpandWildCardPathW(NULL, L"\\Processor(LiberNTNo*)\\% Processor Time", NULL, &Size, 0) == ERROR_SUCCESS &&
       Size == 0, "unmatched instances size %lu\n", Size);
    Size = ARRAYSIZE(Expanded);
    Expanded[0] = L'x';
    ok(PdhExpandWildCardPathW(NULL, L"\\Processor(LiberNTNo*)\\% Processor Time", Expanded, &Size, 0) ==
       ERROR_SUCCESS && Size == 0 && !Expanded[0], "unmatched instances %lu\n", Size);
    Size = ARRAYSIZE(Expanded);
    _snwprintf(Expected, ARRAYSIZE(Expected), L"%s\\Processor(nope)\\%% Processor Time", Machine);
    ok(PdhExpandWildCardPathW(NULL, L"\\Processor(nope)\\% Processor Time", Expanded, &Size, 0) == ERROR_SUCCESS &&
       !wcscmp(Expanded, Expected), "literal instance [%ls]\n", Expanded);
    Size = ARRAYSIZE(Expanded);
    _snwprintf(Expected, ARRAYSIZE(Expected), L"%s\\System\\System Up Time", Machine);
    ok(PdhExpandWildCardPathW(NULL, L"\\System\\System Up Time", Expanded, &Size, 0) == ERROR_SUCCESS &&
       !wcscmp(Expanded, Expected) && Size == wcslen(Expected) + 2, "plain path [%ls] %lu\n", Expanded, Size);
    Size = ARRAYSIZE(Expanded);
    _snwprintf(Expected, ARRAYSIZE(Expected), L"%s\\Processor(*)\\%% Processor Time", Machine);
    ok(PdhExpandWildCardPathW(NULL, L"\\Processor(*)\\% Processor Time", Expanded, &Size, PDH_NOEXPANDINSTANCES) ==
       ERROR_SUCCESS && !wcscmp(Expanded, Expected) && Size == wcslen(Expected) + 2, "instances kept [%ls]\n", Expanded);
    Size = ARRAYSIZE(Expanded);
    _snwprintf(Expected, ARRAYSIZE(Expected), L"%s\\Processor(_Total)\\*", Machine);
    ok(PdhExpandWildCardPathW(NULL, L"\\Processor(_Total)\\*", Expanded, &Size, PDH_NOEXPANDCOUNTERS) == ERROR_SUCCESS &&
       !wcscmp(Expanded, Expected) && Size == wcslen(Expected) + 2, "counters kept [%ls]\n", Expanded);
    Size = 5;
    ok(PdhExpandWildCardPathW(NULL, L"\\System\\System Up Time", Expanded, &Size, 0) == PDH_MORE_DATA &&
       Size == wcslen(Machine) + 24, "short buffer %lu\n", Size);

    CheckError(NULL, L"\\Proc*\\% Processor Time", PDH_CSTATUS_NO_OBJECT);
    CheckError(NULL, L"\\Nope(*)\\X", PDH_CSTATUS_NO_OBJECT);
    CheckError(NULL, L"\\Processor(*)\\Nope", PDH_CSTATUS_NO_COUNTER);
    CheckError(NULL, L"\\Processor(*)\\Nope*", PDH_CSTATUS_NO_COUNTER);
    CheckError(NULL, L"\\System(*)\\System Up Time", PDH_INVALID_PATH);
    CheckError(NULL, L"\\\\LIBERNTNOMACHINE\\Processor(*)\\% Processor Time", PDH_CSTATUS_NO_OBJECT);
    CheckError(NULL, L"Processor(*)\\% Processor Time", PDH_INVALID_PATH);
    CheckError(NULL, NULL, PDH_INVALID_ARGUMENT);
    CheckError(L"C:\\LiberNTNoSuchLog.blg", L"\\System\\*", PDH_FILE_NOT_FOUND);

    Size = sizeof(Ansi);
    ok(PdhExpandWildCardPathA(NULL, "\\System\\System Up Time", Ansi, &Size, 0) == ERROR_SUCCESS &&
       Size == wcslen(Machine) + 24 && !strncmp(Ansi, "\\\\", 2) && !strcmp(Ansi + wcslen(Machine), "\\System\\System Up Time"),
       "ANSI expansion [%s] %lu\n", Ansi, Size);
}
