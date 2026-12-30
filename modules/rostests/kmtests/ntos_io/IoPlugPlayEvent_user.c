/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread waiting for a plug and play event keeps waiting when another thread took the event that woke it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <kmt_test.h>
#include <tlhelp32.h>
#include <ndk/cmfuncs.h>

#define EVENT_BUFFER_SIZE 0x4000

typedef NTSTATUS (NTAPI *PNT_GET_PLUG_PLAY_EVENT)(ULONG, ULONG, PPLUGPLAY_EVENT_BLOCK, ULONG);

static PNT_GET_PLUG_PLAY_EVENT pNtGetPlugPlayEvent;

typedef struct _EVENT_WAITER
{
    HANDLE Thread;
    PVOID Buffer;
    NTSTATUS EmptyBufferStatus;
    NTSTATUS Status;
} EVENT_WAITER, *PEVENT_WAITER;

static
HANDLE
OpenSystemToken(VOID)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Process = NULL, ProcessToken, Token = NULL;
    TOKEN_PRIVILEGES Privileges = { 1 };
    HANDLE Snapshot;
    BOOL More;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &ProcessToken)) return NULL;
    LookupPrivilegeValueW(NULL, L"SeDebugPrivilege", &Privileges.Privileges[0].Luid);
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    AdjustTokenPrivileges(ProcessToken, FALSE, &Privileges, 0, NULL, NULL);
    CloseHandle(ProcessToken);

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (Snapshot == INVALID_HANDLE_VALUE) return NULL;
    for (More = Process32FirstW(Snapshot, &Entry); More && Process == NULL; More = Process32NextW(Snapshot, &Entry))
    {
        if (lstrcmpiW(Entry.szExeFile, L"winlogon.exe") == 0)
            Process = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, Entry.th32ProcessID);
    }
    CloseHandle(Snapshot);
    if (Process == NULL) return NULL;

    if (OpenProcessToken(Process, TOKEN_DUPLICATE, &ProcessToken))
    {
        if (!DuplicateTokenEx(ProcessToken, TOKEN_QUERY | TOKEN_IMPERSONATE, NULL, SecurityImpersonation,
                              TokenImpersonation, &Token))
        {
            Token = NULL;
        }
        CloseHandle(ProcessToken);
    }
    CloseHandle(Process);
    return Token;
}

static
DWORD
WINAPI
WaiterThread(
    _In_ PVOID Parameter)
{
    PEVENT_WAITER Waiter = Parameter;

    Waiter->EmptyBufferStatus = pNtGetPlugPlayEvent(0, 0, Waiter->Buffer, 0);
    if (Waiter->EmptyBufferStatus == STATUS_BUFFER_TOO_SMALL)
        Waiter->Status = pNtGetPlugPlayEvent(0, 0, Waiter->Buffer, EVENT_BUFFER_SIZE);
    return 0;
}

/*
 * Every thread of the test shares one processor and the waiters have the higher priority,
 * so the reporting thread only runs while each waiter is blocked in its wait.
 */
START_TEST(IoPlugPlayEvent)
{
    EVENT_WAITER Waiters[2] = { 0 };
    HANDLE Threads[RTL_NUMBER_OF(Waiters)];
    DWORD_PTR ProcessMask, SystemMask;
    HANDLE Token;
    ULONG Index, Count = 0;

    pNtGetPlugPlayEvent = (PNT_GET_PLUG_PLAY_EVENT)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtGetPlugPlayEvent");
    if (pNtGetPlugPlayEvent == NULL)
    {
        skip(FALSE, "NtGetPlugPlayEvent is not exported\n");
        return;
    }

    Token = OpenSystemToken();
    ok(Token != NULL, "no token of the local system account: %lu\n", GetLastError());
    if (Token == NULL) return;

    GetProcessAffinityMask(GetCurrentProcess(), &ProcessMask, &SystemMask);
    SetProcessAffinityMask(GetCurrentProcess(), ProcessMask & (~ProcessMask + 1));
    SetThreadPriorityBoost(GetCurrentThread(), TRUE);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);

    for (Index = 0; Index < RTL_NUMBER_OF(Waiters); Index++)
    {
        Waiters[Index].Status = STATUS_PENDING;
        Waiters[Index].Buffer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, EVENT_BUFFER_SIZE);
        Waiters[Index].Thread = CreateThread(NULL, 0, WaiterThread, &Waiters[Index], CREATE_SUSPENDED, NULL);
        ok(Waiters[Index].Buffer != NULL && Waiters[Index].Thread != NULL, "waiter %lu not created\n", Index);
        if (Waiters[Index].Buffer == NULL || Waiters[Index].Thread == NULL) break;

        ok(SetThreadToken(&Waiters[Index].Thread, Token), "SetThreadToken failed: %lu\n", GetLastError());
        ok(SetThreadPriority(Waiters[Index].Thread, THREAD_PRIORITY_TIME_CRITICAL),
           "SetThreadPriority failed: %lu\n", GetLastError());
        Threads[Count++] = Waiters[Index].Thread;
    }

    if (Count == RTL_NUMBER_OF(Waiters))
    {
        for (Index = 0; Index < Count; Index++) ResumeThread(Threads[Index]);

        /* The plug and play service waits too, so it can take events the waiters are still owed */
        while (WaitForMultipleObjects(Count, Threads, TRUE, 0) == WAIT_TIMEOUT)
        {
            if (KmtRunKernelTest("IoPlugPlayEventReport") != ERROR_SUCCESS) break;
        }

        for (Index = 0; Index < Count; Index++)
        {
            ok_eq_hex(Waiters[Index].EmptyBufferStatus, STATUS_BUFFER_TOO_SMALL);
            ok_eq_hex(Waiters[Index].Status, STATUS_SUCCESS);
        }
    }

    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
    SetProcessAffinityMask(GetCurrentProcess(), ProcessMask);
    CloseHandle(Token);
}
