/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests entering and leaving the critical policy sections from different threads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <userenv.h>

typedef struct _LEAVE_CONTEXT
{
    HANDLE Section;
    BOOL Result;
    DWORD Error;
} LEAVE_CONTEXT, *PLEAVE_CONTEXT;

static DWORD WINAPI LeaveThread(LPVOID Parameter)
{
    PLEAVE_CONTEXT Context = Parameter;

    SetLastError(0xdeadbeef);
    Context->Result = LeaveCriticalPolicySection(Context->Section);
    Context->Error = GetLastError();
    return 0;
}

static DWORD WINAPI EnterThread(LPVOID Parameter)
{
    PLEAVE_CONTEXT Context = Parameter;

    Context->Section = EnterCriticalPolicySection(Context->Result);
    Context->Error = GetLastError();
    return 0;
}

static void TestSameThread(BOOL Machine)
{
    HANDLE Section;
    BOOL Result;

    Section = EnterCriticalPolicySection(Machine);
    ok(Section != NULL, "machine %d: EnterCriticalPolicySection failed, error %lu\n", Machine, GetLastError());
    if (Section == NULL)
        return;
    SetLastError(0xdeadbeef);
    Result = LeaveCriticalPolicySection(Section);
    ok(Result, "machine %d: LeaveCriticalPolicySection failed, error %lu\n", Machine, GetLastError());
}

static void TestOtherThread(BOOL Machine)
{
    LEAVE_CONTEXT Context = { NULL, FALSE, 0 };
    HANDLE Thread;

    Context.Section = EnterCriticalPolicySection(Machine);
    ok(Context.Section != NULL, "machine %d: EnterCriticalPolicySection failed, error %lu\n", Machine, GetLastError());
    if (Context.Section == NULL)
        return;
    Thread = CreateThread(NULL, 0, LeaveThread, &Context, 0, NULL);
    ok(Thread != NULL, "machine %d: CreateThread failed, error %lu\n", Machine, GetLastError());
    if (Thread == NULL)
    {
        LeaveCriticalPolicySection(Context.Section);
        return;
    }
    ok(WaitForSingleObject(Thread, INFINITE) == WAIT_OBJECT_0, "machine %d: wait for the leaving thread failed\n",
       Machine);
    CloseHandle(Thread);
    ok(Context.Result, "machine %d: LeaveCriticalPolicySection from another thread failed, error %lu\n", Machine,
       Context.Error);
}

static void TestEnteredByEndedThread(BOOL Machine)
{
    LEAVE_CONTEXT Context = { NULL, Machine, 0 };
    HANDLE Thread;
    BOOL Result;

    Thread = CreateThread(NULL, 0, EnterThread, &Context, 0, NULL);
    ok(Thread != NULL, "machine %d: CreateThread failed, error %lu\n", Machine, GetLastError());
    if (Thread == NULL)
        return;
    ok(WaitForSingleObject(Thread, INFINITE) == WAIT_OBJECT_0, "machine %d: wait for the entering thread failed\n",
       Machine);
    CloseHandle(Thread);
    ok(Context.Section != NULL, "machine %d: EnterCriticalPolicySection in a thread failed, error %lu\n", Machine,
       Context.Error);
    if (Context.Section == NULL)
        return;
    SetLastError(0xdeadbeef);
    Result = LeaveCriticalPolicySection(Context.Section);
    ok(Result, "machine %d: LeaveCriticalPolicySection after the entering thread ended failed, error %lu\n", Machine,
       GetLastError());
}

static BOOL IsLocalSystem(void)
{
    BYTE Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    BYTE SystemSid[SECURITY_MAX_SID_SIZE];
    DWORD Size = sizeof(SystemSid);
    HANDLE Token;
    BOOL Result;

    if (!CreateWellKnownSid(WinLocalSystemSid, NULL, SystemSid, &Size) ||
        !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return FALSE;
    Result = GetTokenInformation(Token, TokenUser, Buffer, sizeof(Buffer), &Size) &&
             EqualSid(((PTOKEN_USER)Buffer)->User.Sid, SystemSid);
    CloseHandle(Token);
    return Result;
}

START_TEST(CriticalPolicySection)
{
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = LeaveCriticalPolicySection(NULL);
    ok(!Result, "LeaveCriticalPolicySection(NULL) succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "LeaveCriticalPolicySection(NULL) set error %lu\n", GetLastError());

    TestSameThread(TRUE);
    TestOtherThread(TRUE);
    TestEnteredByEndedThread(TRUE);
    if (IsLocalSystem())
    {
        skip("LocalSystem has no user policy section\n");
        return;
    }
    TestSameThread(FALSE);
    TestOtherThread(FALSE);
    TestEnteredByEndedThread(FALSE);
}
