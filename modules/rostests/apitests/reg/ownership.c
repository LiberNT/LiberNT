/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify reg.exe query/find release every allocation they own
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * The production reg.c and query.c are compiled into this test binary with
 * the CRT allocation entry points interposed through the tracker in
 * regalloc.c.  Each case drives the real reg_query and then requires a
 * balanced ledger: nothing still allocated, no invalid or double frees, and
 * every allocation released.  On the unfixed source each successful or
 * failing operation leaves the get_long_key copy allocated, so the balance
 * checks pin the ownership fix.
 */

#include "regalloc.h"

#include <apitest.h>
#include <strsafe.h>

int reg_query(int argc, WCHAR *argvW[]);

/* lntcmd!CmdLoadString is CmdCopyString(GetModuleHandleW(NULL), Id): a
   caller-owned malloc copy of the string resource held in the executable
   module, released by the production code through free().  That allocation
   shape is part of the ownership contract under test, so the interposition
   reproduces it exactly with a ledger-tracked allocation; the production
   free() pairs in the ledger exactly as it does at runtime.  lntcmd.dll
   itself is host-locked (sdk/lib/crt/startup/hostcheck.c) and cannot load
   on the Windows 11 reference, which is why the boundary is reproduced
   locally rather than imported. */
PCWSTR RegTestCmdLoadString(UINT Id)
{
    PCWSTR Resource;
    PWSTR Text;
    int Length = LoadStringW(GetModuleHandleW(NULL), Id, (PWSTR)&Resource, 0);

    Text = RegTrackMalloc((Length + 1) * sizeof(WCHAR));
    if (!Text)
        ExitProcess(ERROR_NOT_ENOUGH_MEMORY);
    if (Length)
        memcpy(Text, Resource, Length * sizeof(WCHAR));
    Text[Length] = UNICODE_NULL;
    return Text;
}

static HANDLE RealOutput;
static HANDLE NullOutput;

static void SilenceOutput(void)
{
    RealOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    NullOutput = CreateFileW(L"NUL",
                             GENERIC_WRITE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE,
                             NULL,
                             OPEN_EXISTING,
                             FILE_ATTRIBUTE_NORMAL,
                             NULL);
    if (NullOutput != INVALID_HANDLE_VALUE)
        SetStdHandle(STD_OUTPUT_HANDLE, NullOutput);
}

static void RestoreOutput(void)
{
    if (NullOutput != INVALID_HANDLE_VALUE)
    {
        SetStdHandle(STD_OUTPUT_HANDLE, RealOutput);
        CloseHandle(NullOutput);
        NullOutput = INVALID_HANDLE_VALUE;
    }
}

static void CheckBalanced(const char *Case)
{
    ok_eq_uint(RegTrackInvalidFrees(), 0);
    ok_eq_uint(RegTrackDoubleFrees(), 0);
    ok_eq_uint(RegTrackOverflows(), 0);
    ok_eq_uint(RegTrackActiveCount(), 0);
    ok(RegTrackFreeCount() == RegTrackCount(),
       "%s: %u allocations but only %u freed\n",
       Case, RegTrackCount(), RegTrackFreeCount());
}

/* reg_query mutates the key argument while parsing, so every argument vector
   is built in writable storage rather than string literals. */
static int RunQueryCase(WCHAR *Key, const WCHAR *Extra1, const WCHAR *Extra2, const WCHAR *Extra3)
{
    WCHAR Reg[8], Query[8];
    WCHAR Switch1[16], Switch2[16], Switch3[16];
    WCHAR *Arguments[8];
    int Count = 0;
    int Result;

    lstrcpyW(Reg, L"reg");
    lstrcpyW(Query, L"query");
    Arguments[Count++] = Reg;
    Arguments[Count++] = Query;
    Arguments[Count++] = Key;
    if (Extra1 != NULL)
    {
        lstrcpynW(Switch1, Extra1, ARRAYSIZE(Switch1));
        Arguments[Count++] = Switch1;
    }
    if (Extra2 != NULL)
    {
        lstrcpynW(Switch2, Extra2, ARRAYSIZE(Switch2));
        Arguments[Count++] = Switch2;
    }
    if (Extra3 != NULL)
    {
        lstrcpynW(Switch3, Extra3, ARRAYSIZE(Switch3));
        Arguments[Count++] = Switch3;
    }

    RegTrackReset();
    SilenceOutput();
    Result = reg_query(Count, Arguments);
    RestoreOutput();
    return Result;
}

START_TEST(ownership)
{
    static const WCHAR AlphaData[] = L"first";
    WCHAR KeyPath[128];
    WCHAR Argument[160];
    WCHAR SubPath[160];
    HKEY Key, SubKey;
    DWORD DwordValue;
    DWORD Disposition;
    DWORD Attempt;
    LONG Result;
    BOOL KeyCreated;
    int QueryResult;
    UINT QueryAllocations;

    /* A fresh key this run owns, proven by the creation disposition, with
       one string value, one dword value and one populated subkey so the
       plain, recursive and find operations all have deterministic content. */
    KeyCreated = FALSE;
    Result = ERROR_SUCCESS;
    for (Attempt = 0; Attempt < 16 && !KeyCreated; Attempt++)
    {
        StringCchPrintfW(KeyPath,
                         ARRAYSIZE(KeyPath),
                         L"Software\\LiberNTRegQueryOwnerTest%lu-%lu",
                         GetCurrentProcessId(),
                         Attempt);
        Result = RegCreateKeyExW(HKEY_CURRENT_USER,
                                 KeyPath,
                                 0,
                                 NULL,
                                 REG_OPTION_NON_VOLATILE,
                                 KEY_SET_VALUE | KEY_READ | KEY_WRITE,
                                 NULL,
                                 &Key,
                                 &Disposition);
        if (Result != ERROR_SUCCESS)
            break;
        if (Disposition == REG_CREATED_NEW_KEY)
        {
            KeyCreated = TRUE;
            break;
        }
        RegCloseKey(Key);
    }
    ok(KeyCreated, "failed to create a fresh test key, last error %ld\n", Result);
    if (!KeyCreated)
        return;

    Result = RegSetValueExW(Key, L"Alpha", 0, REG_SZ, (const BYTE *)AlphaData, sizeof(AlphaData));
    ok_eq_long(Result, ERROR_SUCCESS);
    DwordValue = 42;
    Result = RegSetValueExW(Key, L"Beta", 0, REG_DWORD, (const BYTE *)&DwordValue, sizeof(DwordValue));
    ok_eq_long(Result, ERROR_SUCCESS);

    Result = RegCreateKeyExW(Key, L"sub", 0, NULL, REG_OPTION_NON_VOLATILE,
                             KEY_SET_VALUE | KEY_READ, NULL, &SubKey, &Disposition);
    ok_eq_long(Result, ERROR_SUCCESS);
    if (Result == ERROR_SUCCESS)
    {
        Result = RegSetValueExW(SubKey, L"Gamma", 0, REG_SZ, (const BYTE *)AlphaData, sizeof(AlphaData));
        ok_eq_long(Result, ERROR_SUCCESS);
        RegCloseKey(SubKey);
    }
    RegCloseKey(Key);

    /* Case 1: plain query of the populated key.  The unfixed source leaves
       the key-name copy allocated, so the balance checks pin the fix. */
    StringCchPrintfW(Argument, ARRAYSIZE(Argument), L"HKCU\\%s", KeyPath);
    lstrcpyW(SubPath, Argument);
    QueryResult = RunQueryCase(SubPath, NULL, NULL, NULL);
    QueryAllocations = RegTrackCount();
    ok_eq_int(QueryResult, 0);
    ok(QueryAllocations >= 1, "plain query exercised only %u allocations\n", QueryAllocations);
    CheckBalanced("plain-query");

    /* Case 2: recursive query over the key and its subkey. */
    StringCchPrintfW(Argument, ARRAYSIZE(Argument), L"HKCU\\%s", KeyPath);
    lstrcpyW(SubPath, Argument);
    QueryResult = RunQueryCase(SubPath, L"/s", NULL, NULL);
    ok_eq_int(QueryResult, 0);
    CheckBalanced("recursive-query");

    /* Case 3: find operation over the same key, matching a value name. */
    StringCchPrintfW(Argument, ARRAYSIZE(Argument), L"HKCU\\%s", KeyPath);
    lstrcpyW(SubPath, Argument);
    QueryResult = RunQueryCase(SubPath, L"/f", L"Alpha", L"/s");
    ok_eq_int(QueryResult, 0);
    CheckBalanced("find");

    /* Case 4: key that does not exist still allocates the key name before
       the open fails; the fixed source releases it on this path as well. */
    StringCchPrintfW(Argument, ARRAYSIZE(Argument), L"HKCU\\%s-not-present", KeyPath);
    lstrcpyW(SubPath, Argument);
    QueryResult = RunQueryCase(SubPath, NULL, NULL, NULL);
    ok_eq_int(QueryResult, 1);
    CheckBalanced("key-not-present");

    /* Case 5: invalid switch exits before any ownership is taken. */
    StringCchPrintfW(Argument, ARRAYSIZE(Argument), L"HKCU\\%s", KeyPath);
    lstrcpyW(SubPath, Argument);
    QueryResult = RunQueryCase(SubPath, L"/z", NULL, NULL);
    ok_eq_int(QueryResult, 1);
    CheckBalanced("invalid-syntax");

    /* Remove only what this run created. */
    StringCchPrintfW(SubPath, ARRAYSIZE(SubPath), L"%s\\sub", KeyPath);
    RegDeleteKeyW(HKEY_CURRENT_USER, SubPath);
    RegDeleteKeyW(HKEY_CURRENT_USER, KeyPath);
}
