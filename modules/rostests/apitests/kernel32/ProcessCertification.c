/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the DLLs that decide whether a program may start
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "appcertdll/record.h"

#define CERT_KEY L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\AppCertDlls"
#define CERT_VALUE L"LiberNT test"

static WCHAR Self[MAX_PATH], Dll[MAX_PATH];
static APPCERT_RECORD *Record;

static DWORD
Start(PCWSTR Application)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Command[] = L"x";

    if (!CreateProcessW(Application, Command, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Process))
        return GetLastError();
    TerminateProcess(Process.hProcess, 0);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return ERROR_SUCCESS;
}

static void
CheckCalls(LONG First, LONG Count, ULONG Second)
{
    LONG i;

    ok_long(Record->Loads, 1);
    ok_long(Record->Calls, First + Count);
    for (i = First; i < First + Count; i++)
    {
        ok(Record->Reasons[i] == (i % 2 ? Second : 1), "call %ld: reason %lu\n", i, Record->Reasons[i]);
        ok(!lstrcmpiW(Record->Paths[i], Self), "call %ld: path '%S'\n", i, Record->Paths[i]);
    }
}

/* The DLLs are loaded once in a process, so each answer needs a process of its own */
static void
RunChild(DWORD Expected)
{
    if (Expected)
    {
        ok_long(Start(Self), Expected);
        CheckCalls(0, 2, 3);
        ok_long(Start(Self), Expected);
        CheckCalls(2, 2, 3);
        return;
    }
    ok_long(Start(L"no such program.exe"), ERROR_FILE_NOT_FOUND);
    ok_long(Start(Dll), ERROR_BAD_EXE_FORMAT);
    ok_long(Record->Calls, 0);
    ok_long(Start(Self), ERROR_SUCCESS);
    CheckCalls(0, 2, 2);
    ok_long(Start(Self), ERROR_SUCCESS);
    CheckCalls(2, 2, 2);
}

static void
TestAnswer(HKEY Key, DWORD Type, PCWSTR Value, LONG Answer, DWORD Expected)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Command[MAX_PATH + 64];

    ZeroMemory(Record, sizeof(*Record));
    Record->Answer = Answer;
    ok_long(RegSetValueExW(Key, CERT_VALUE, 0, Type, (const BYTE *)Value, (lstrlenW(Value) + 1) * sizeof(WCHAR)), ERROR_SUCCESS);
    StringCchPrintfW(Command, RTL_NUMBER_OF(Command), L"\"%s\" ProcessCertification %lu", Self, Expected);
    if (CreateProcessW(Self, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        winetest_wait_child_process(Process.hProcess);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    else
    {
        ok(FALSE, "no child, error %lu\n", GetLastError());
    }
    ok_long(Record->Loads, 1);
}

START_TEST(ProcessCertification)
{
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);
    HANDLE Section;
    HKEY Key;

    GetModuleFileNameW(NULL, Self, RTL_NUMBER_OF(Self));
    StringCchCopyW(Dll, RTL_NUMBER_OF(Dll), Self);
    wcscpy(wcsrchr(Dll, L'\\') + 1, L"kernel32_appcert.dll");
    if (GetFileAttributesW(Dll) == INVALID_FILE_ATTRIBUTES)
    {
        skip("%S is missing\n", Dll);
        return;
    }
    Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Record), APPCERT_RECORD_NAME);
    Record = Section ? MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, sizeof(*Record)) : NULL;
    ok(Record != NULL, "no record, error %lu\n", GetLastError());
    if (!Record)
        return;
    if (Count > 2)
    {
        RunChild(strtoul(Arguments[2], NULL, 10));
        return;
    }

    /* This process finds out that there are no DLLs before there is one */
    ok_long(Start(Self), ERROR_SUCCESS);
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, CERT_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) != ERROR_SUCCESS)
    {
        skip("no access to the registry key\n");
        return;
    }
    TestAnswer(Key, REG_SZ, Dll, STATUS_SUCCESS, ERROR_SUCCESS);
    TestAnswer(Key, REG_EXPAND_SZ, Dll, 0x40000000, ERROR_SUCCESS);
    TestAnswer(Key, REG_SZ, Dll, STATUS_ACCESS_DENIED, ERROR_ACCESS_DENIED);
    TestAnswer(Key, REG_SZ, Dll, STATUS_ACCESS_DISABLED_BY_POLICY_DEFAULT, ERROR_ACCESS_DISABLED_BY_POLICY);
    RegDeleteValueW(Key, CERT_VALUE);
    RegCloseKey(Key);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, CERT_KEY);
    UnmapViewOfFile(Record);
    CloseHandle(Section);
}
