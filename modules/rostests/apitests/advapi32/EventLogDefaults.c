/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the size and retention a new installation gives the classic event logs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define EVENTLOG_KEY L"SYSTEM\\CurrentControlSet\\Services\\EventLog\\"

static VOID
CheckLogDefaults(PCWSTR Log)
{
    WCHAR Key[128];
    DWORD MaxSize = 0, Retention = 0xdeadbeef, Size;
    LONG Status;

    StringCchPrintfW(Key, _countof(Key), L"%s%s", EVENTLOG_KEY, Log);
    Size = sizeof(MaxSize);
    Status = RegGetValueW(HKEY_LOCAL_MACHINE, Key, L"MaxSize", RRF_RT_REG_DWORD, NULL, &MaxSize, &Size);
    ok(Status == ERROR_SUCCESS, "The %ls log has no MaxSize (error %ld)\n", Log, Status);
    ok(MaxSize == 20 * 1024 * 1024, "The %ls log holds %lu bytes instead of 20 MB\n", Log, MaxSize);
    Size = sizeof(Retention);
    Status = RegGetValueW(HKEY_LOCAL_MACHINE, Key, L"Retention", RRF_RT_REG_DWORD, NULL, &Retention, &Size);
    ok(Status == ERROR_SUCCESS || Status == ERROR_FILE_NOT_FOUND, "Reading the retention of the %ls log failed (error %ld)\n",
       Log, Status);
    ok(Status == ERROR_FILE_NOT_FOUND || Retention == 0,
       "The %ls log keeps its records for %lu seconds instead of overwriting the oldest ones as needed\n", Log,
       Retention);
}

START_TEST(EventLogDefaults)
{
    CheckLogDefaults(L"Application");
    CheckLogDefaults(L"System");
    CheckLogDefaults(L"Security");
}
