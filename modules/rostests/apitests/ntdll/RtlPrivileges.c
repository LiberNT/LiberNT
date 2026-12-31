/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the privilege and self impersonation routines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define NO_LEVEL 99

typedef NTSTATUS (NTAPI *PFN_IMPERSONATE_EX)(ULONG, ACCESS_MASK, PHANDLE);

static ULONG Held[2];
static ULONG Missing;

static
ULONG
PrivilegeState(
    _In_ HANDLE Token,
    _In_ ULONG Privilege)
{
    ULONGLONG Buffer[128];
    PTOKEN_PRIVILEGES Privileges = (PTOKEN_PRIVILEGES)Buffer;
    ULONG Index, Length;

    if (!NT_SUCCESS(NtQueryInformationToken(Token, TokenPrivileges, Buffer, sizeof(Buffer), &Length)))
        return 98;
    for (Index = 0; Index < Privileges->PrivilegeCount; Index++)
    {
        if (Privileges->Privileges[Index].Luid.LowPart == Privilege)
            return (Privileges->Privileges[Index].Attributes & SE_PRIVILEGE_ENABLED) != 0;
    }
    return 97;
}

static
VOID
CheckState_(
    _In_ ULONG Line,
    _In_ ULONG Level,
    _In_ ULONG ThreadState,
    _In_ ULONG ProcessState)
{
    HANDLE Token;
    ULONG Found = NO_LEVEL, Length, State = 0;

    if (NT_SUCCESS(NtOpenThreadToken(NtCurrentThread(), TOKEN_QUERY, TRUE, &Token)))
    {
        NtQueryInformationToken(Token, TokenImpersonationLevel, &Found, sizeof(Found), &Length);
        State = PrivilegeState(Token, Held[0]);
        NtClose(Token);
    }
    ok_(__FILE__, Line)(Found == Level, "Level %lu, expected %lu\n", Found, Level);
    ok_(__FILE__, Line)(State == ThreadState, "Thread privilege %lu\n", State);

    if (Found == SecurityIdentification)
        return;
    NtOpenProcessToken(NtCurrentProcess(), TOKEN_QUERY, &Token);
    State = PrivilegeState(Token, Held[0]);
    NtClose(Token);
    ok_(__FILE__, Line)(State == ProcessState, "Process privilege %lu\n", State);
}
#define CheckState(Level, Thread, Process) CheckState_(__LINE__, Level, Thread, Process)

static
VOID
SetThreadTokenHandle(
    _In_opt_ HANDLE Token)
{
    NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &Token, sizeof(Token));
}

static
VOID
TestAdjust(VOID)
{
    BOOLEAN Old;

    Old = 9;
    ok_ntstatus(RtlAdjustPrivilege(Held[0], TRUE, FALSE, &Old), STATUS_SUCCESS);
    ok_int(Old, FALSE);
    CheckState(NO_LEVEL, 0, 1);
    ok_ntstatus(RtlAdjustPrivilege(Held[0], TRUE, FALSE, &Old), STATUS_SUCCESS);
    ok_int(Old, TRUE);
    ok_ntstatus(RtlAdjustPrivilege(Held[0], FALSE, FALSE, &Old), STATUS_SUCCESS);
    ok_int(Old, TRUE);
    CheckState(NO_LEVEL, 0, 0);
    ok_ntstatus(RtlAdjustPrivilege(Held[0], FALSE, FALSE, &Old), STATUS_SUCCESS);
    ok_int(Old, FALSE);
    Old = 9;
    ok_ntstatus(RtlAdjustPrivilege(Missing, TRUE, FALSE, &Old), STATUS_PRIVILEGE_NOT_HELD);
    ok_int(Old, 9);
    ok_ntstatus(RtlAdjustPrivilege(Held[0], TRUE, TRUE, &Old), STATUS_NO_TOKEN);
    ok_int(Old, 9);

    ok_ntstatus(RtlImpersonateSelf(SecurityImpersonation), STATUS_SUCCESS);
    CheckState(SecurityImpersonation, 0, 0);
    ok_ntstatus(RtlAdjustPrivilege(Held[0], TRUE, TRUE, &Old), STATUS_SUCCESS);
    ok_int(Old, FALSE);
    CheckState(SecurityImpersonation, 1, 0);
    SetThreadTokenHandle(NULL);
}

static
VOID
TestImpersonate(VOID)
{
    PFN_IMPERSONATE_EX ImpersonateEx = (PFN_IMPERSONATE_EX)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlImpersonateSelfEx");
    OBJECT_BASIC_INFORMATION Basic;
    NTSTATUS Status;
    HANDLE Token;
    LONG Level;

    for (Level = -1; Level < 6; Level++)
    {
        BOOLEAN Valid = Level >= 0 && Level <= 3;

        Status = RtlImpersonateSelf(Level);
        ok(Status == (Valid ? STATUS_SUCCESS : STATUS_BAD_IMPERSONATION_LEVEL), "Level %ld: %lx\n", Level, Status);
        Status = NtOpenThreadToken(NtCurrentThread(), TOKEN_QUERY, TRUE, &Token);
        ok(Status == (Level > 0 && Valid ? STATUS_SUCCESS : Valid ? STATUS_CANT_OPEN_ANONYMOUS : STATUS_NO_TOKEN),
           "Level %ld: open %lx\n", Level, Status);
        if (NT_SUCCESS(Status))
            NtClose(Token);
        SetThreadTokenHandle(NULL);

        if (!ImpersonateEx)
            continue;
        Token = (HANDLE)7;
        Status = ImpersonateEx(Level, TOKEN_QUERY, &Token);
        ok(Status == (Valid ? STATUS_SUCCESS : STATUS_BAD_IMPERSONATION_LEVEL), "Ex, level %ld: %lx\n", Level, Status);
        if (Valid && Token != (HANDLE)7)
        {
            ok_ntstatus(NtQueryObject(Token, ObjectBasicInformation, &Basic, sizeof(Basic), NULL), STATUS_SUCCESS);
            ok(Basic.GrantedAccess == (TOKEN_QUERY | TOKEN_IMPERSONATE), "Access %lx\n", Basic.GrantedAccess);
            NtClose(Token);
        }
        else
        {
            ok(!Valid && Token == (HANDLE)7, "Ex, level %ld: token %p\n", Level, Token);
        }
        SetThreadTokenHandle(NULL);
    }

    ok(ImpersonateEx != NULL, "RtlImpersonateSelfEx is missing\n");
    if (ImpersonateEx)
    {
        ok_ntstatus(ImpersonateEx(9, TOKEN_QUERY, NULL), STATUS_INVALID_PARAMETER_2);
        CheckState(NO_LEVEL, 0, 0);
        ok_ntstatus(ImpersonateEx(SecurityImpersonation, 0, NULL), STATUS_SUCCESS);
        CheckState(SecurityImpersonation, 0, 0);
        SetThreadTokenHandle(NULL);
    }
}

static
VOID
TestAcquire(VOID)
{
    ULONG Privileges[60], Flags, Level, Index;
    NTSTATUS Status;
    PVOID State, Second;

    for (Flags = 0; Flags < 4; Flags++)
    {
        for (Level = 0; Level < 4; Level++)
        {
            ULONG Start = Level ? Level : NO_LEVEL;

            if (Level)
                ok_ntstatus(RtlImpersonateSelf(Level), STATUS_SUCCESS);
            Privileges[0] = Held[0];
            Privileges[1] = Missing;
            State = NULL;
            Status = RtlAcquirePrivilege(Privileges, 1 + (Level & 1), Flags, &State);
            ok(Status == STATUS_SUCCESS, "Flags %lx, level %lu: %lx\n", Flags, Level, Status);
            if (!NT_SUCCESS(Status))
                continue;
            if (Flags & RTL_ACQUIRE_PRIVILEGE_PROCESS)
                CheckState(NO_LEVEL, 0, 1);
            else if (Level && !Flags)
                CheckState(Level, 1, 0);
            else
                CheckState(SecurityDelegation, 1, 0);
            RtlReleasePrivilege(State);
            CheckState(Start, 0, 0);
            SetThreadTokenHandle(NULL);
        }
    }

    ok_ntstatus(RtlImpersonateSelf(SecurityAnonymous), STATUS_SUCCESS);
    State = (PVOID)7;
    ok_ntstatus(RtlAcquirePrivilege(Privileges, 1, 0, &State), STATUS_CANT_OPEN_ANONYMOUS);
    ok_ntstatus(RtlAcquirePrivilege(Privileges, 1, RTL_ACQUIRE_PRIVILEGE_REVERT, &State), STATUS_CANT_OPEN_ANONYMOUS);
    SetThreadTokenHandle(NULL);

    for (Flags = 4; Flags != 0; Flags <<= 1)
        ok_ntstatus(RtlAcquirePrivilege(Privileges, 1, Flags, &State), STATUS_INVALID_PARAMETER);
    ok_ntstatus(RtlAcquirePrivilege(Privileges, 0, 0, &State), STATUS_NO_MEMORY);
    ok_ntstatus(RtlAcquirePrivilege(&Missing, 1, 0, &State), STATUS_PRIVILEGE_NOT_HELD);
    ok(State == (PVOID)7, "State %p\n", State);
    CheckState(NO_LEVEL, 0, 0);

    for (Index = 0; Index < RTL_NUMBER_OF(Privileges); Index++)
        Privileges[Index] = Missing;
    Status = RtlAcquirePrivilege(Privileges, 2, 0, &State);
    ok(Status == STATUS_SUCCESS, "Two missing privileges: %lx\n", Status);
    if (NT_SUCCESS(Status))
        RtlReleasePrivilege(State);
    for (Index = 0; Index < RTL_NUMBER_OF(Privileges); Index++)
        Privileges[Index] = Held[Index & 1];
    ok_ntstatus(RtlAcquirePrivilege(Privileges, RTL_NUMBER_OF(Privileges), 0, &State), STATUS_SUCCESS);
    CheckState(SecurityDelegation, 1, 0);
    RtlReleasePrivilege(State);
    CheckState(NO_LEVEL, 0, 0);

    ok_ntstatus(RtlAcquirePrivilege(&Held[1], 1, 0, &State), STATUS_SUCCESS);
    CheckState(SecurityDelegation, 0, 0);
    ok_ntstatus(RtlAcquirePrivilege(&Held[0], 1, 0, &Second), STATUS_SUCCESS);
    CheckState(SecurityDelegation, 1, 0);
    RtlReleasePrivilege(Second);
    CheckState(SecurityDelegation, 0, 0);
    RtlReleasePrivilege(State);
    CheckState(NO_LEVEL, 0, 0);
}

START_TEST(RtlPrivileges)
{
    HANDLE Token;
    ULONG Index, Count = 0;
    BOOLEAN Old;

    ok_ntstatus(NtOpenProcessToken(NtCurrentProcess(), TOKEN_QUERY, &Token), STATUS_SUCCESS);
    for (Index = SE_MIN_WELL_KNOWN_PRIVILEGE; Index <= SE_INC_WORKING_SET_PRIVILEGE; Index++)
    {
        if (PrivilegeState(Token, Index) == 97)
            Missing = Index;
        else if (Index != SE_CHANGE_NOTIFY_PRIVILEGE && Count < 2)
            Held[Count++] = Index;
    }
    NtClose(Token);
    if (Count < 2 || !Missing)
    {
        skip("The token holds %lu privileges, missing %lu\n", Count, Missing);
        return;
    }
    RtlAdjustPrivilege(Held[0], FALSE, FALSE, &Old);
    RtlAdjustPrivilege(Held[1], FALSE, FALSE, &Old);

    TestAdjust();
    TestImpersonate();
    TestAcquire();
}
