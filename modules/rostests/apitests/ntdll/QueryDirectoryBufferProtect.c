/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test a directory query whose buffer loses its access while it runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define RUN_TIME 3000

static PVOID s_Page;
static volatile LONG s_Stop;

static DWORD WINAPI Protector(LPVOID Parameter)
{
    DWORD Old;

    while (!s_Stop)
    {
        VirtualProtect(s_Page, 4096, PAGE_NOACCESS, &Old);
        VirtualProtect(s_Page, 4096, PAGE_READWRITE, &Old);
    }
    return 0;
}

START_TEST(QueryDirectoryBufferProtect)
{
    UNICODE_STRING Root = RTL_CONSTANT_STRING(L"\\");
    OBJECT_ATTRIBUTES Attributes;
    ULONG Calls = 0, Listed = 0, Faulted = 0, Other = 0, Context, Returned;
    NTSTATUS Status, Odd = STATUS_SUCCESS;
    HANDLE Directory, Worker;
    DWORD Start;

    InitializeObjectAttributes(&Attributes, &Root, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenDirectoryObject(&Directory, DIRECTORY_QUERY, &Attributes);
    ok(Status == STATUS_SUCCESS, "NtOpenDirectoryObject returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;

    s_Page = VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(s_Page != NULL, "VirtualAlloc failed: %lu\n", GetLastError());
    if (!s_Page)
    {
        NtClose(Directory);
        return;
    }

    Context = 0;
    Status = NtQueryDirectoryObject(Directory, s_Page, 4096, FALSE, TRUE, &Context, &Returned);
    ok(Status == STATUS_SUCCESS || Status == STATUS_MORE_ENTRIES, "NtQueryDirectoryObject returned 0x%lx\n", Status);

    Worker = CreateThread(NULL, 0, Protector, NULL, 0, NULL);
    ok(Worker != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Worker)
    {
        Start = GetTickCount();
        while (GetTickCount() - Start < RUN_TIME)
        {
            Context = 0;
            Status = NtQueryDirectoryObject(Directory, s_Page, 4096, FALSE, TRUE, &Context, &Returned);
            Calls++;
            if (Status == STATUS_SUCCESS || Status == STATUS_MORE_ENTRIES)
                Listed++;
            else if (Status == STATUS_ACCESS_VIOLATION)
                Faulted++;
            else
            {
                Other++;
                Odd = Status;
            }
        }
        s_Stop = 1;
        WaitForSingleObject(Worker, INFINITE);
        CloseHandle(Worker);
    }

    ok(Other == 0, "%lu of %lu calls returned 0x%lx\n", Other, Calls, Odd);
    ok(Listed != 0, "none of %lu calls listed the directory\n", Calls);
    trace("%lu calls, %lu listed, %lu found the buffer without access\n", Calls, Listed, Faulted);

    Context = 0;
    Status = NtQueryDirectoryObject(Directory, s_Page, 4096, FALSE, TRUE, &Context, &Returned);
    ok(Status == STATUS_SUCCESS || Status == STATUS_MORE_ENTRIES, "NtQueryDirectoryObject returned 0x%lx afterwards\n", Status);

    VirtualFree(s_Page, 0, MEM_RELEASE);
    NtClose(Directory);
}
