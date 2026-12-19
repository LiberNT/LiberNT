/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the access a toolhelp snapshot handle grants
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <tlhelp32.h>
#include <ndk/obfuncs.h>

START_TEST(ToolhelpSnapshot)
{
    static const DWORD Flags[] = { TH32CS_SNAPTHREAD, TH32CS_SNAPPROCESS, TH32CS_SNAPMODULE, TH32CS_SNAPALL };
    OBJECT_BASIC_INFORMATION Basic;
    HANDLE Snapshot;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Flags); i++)
    {
        Snapshot = CreateToolhelp32Snapshot(Flags[i], 0);
        ok(Snapshot != INVALID_HANDLE_VALUE, "flags %lx: CreateToolhelp32Snapshot failed %lu\n", Flags[i], GetLastError());
        if (Snapshot == INVALID_HANDLE_VALUE)
            continue;

        Status = NtQueryObject(Snapshot, ObjectBasicInformation, &Basic, sizeof(Basic), NULL);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok(Basic.GrantedAccess == (STANDARD_RIGHTS_REQUIRED | SECTION_QUERY | SECTION_MAP_READ | SECTION_MAP_WRITE),
               "flags %lx: granted access %lx\n", Flags[i], Basic.GrantedAccess);
        }
        CloseHandle(Snapshot);
    }
}
