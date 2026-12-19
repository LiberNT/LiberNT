/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Black-box argument-validation tests for net.exe user
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 *
 * Pins the Windows 11 reference behavior measured on win11 26300:
 * combining /delete with any property switch, a positional password or
 * /random is a syntax error (exit code 1, account untouched), while a
 * plain /delete and a multi-switch /add both work (exit code 0).
 */

#include <apitest.h>
#include <lm.h>

#include <stdio.h>
#include <string.h>

#include "NetTest.h"

#define NET_TIMEOUT_MS 15000

static const WCHAR User1[] = L"csa3t1";
static const WCHAR User2[] = L"csa3t2";

static BOOL RunNet(PCSTR Arguments, NET_CHILD_RESULT *Result)
{
    BOOL Started = RunNetChild(Arguments, NET_TIMEOUT_MS, Result);

    ok(Started, "failed to start net.exe for: %s\n", Arguments);
    if (!Started)
        return FALSE;
    ok(!Result->TimedOut, "%s: net.exe timed out\n", Arguments);
    ok(Result->WaitResult == WAIT_OBJECT_0,
       "%s: wait result %lu\n", Arguments, Result->WaitResult);
    return TRUE;
}

static BOOL AccountExists(const WCHAR *Name)
{
    LPUSER_INFO_0 Info = NULL;
    NET_API_STATUS Status = NetUserGetInfo(NULL, Name, 0, (LPBYTE *)&Info);

    if (Status == NERR_Success && Info != NULL)
        NetApiBufferFree(Info);
    return Status == NERR_Success;
}

static void ExpectSyntaxError(PCSTR Arguments, PCSTR TestName)
{
    NET_CHILD_RESULT Result;

    if (!RunNet(Arguments, &Result))
        return;

    ok(Result.ExitCode == 1,
       "%s: syntax-error exit code must be 1, got 0x%lx\n",
       TestName, Result.ExitCode);
    ok(Result.ExitCode != 0xC0000005,
       "%s: net.exe must not crash parsing arguments\n", TestName);
}

static void DeleteSilently(const WCHAR *Name)
{
    NetUserDel(NULL, Name);
}

START_TEST(UserDelete)
{
    NET_CHILD_RESULT Result;
    LPUSER_INFO_2 Info2 = NULL;
    NET_API_STATUS Status;

    /* best-effort cleanup of leftovers from a previous interrupted run */
    DeleteSilently(User1);
    DeleteSilently(User2);

    /* setup through the API: the account the delete combinations target */
    {
        USER_INFO_1 Info;

        ZeroMemory(&Info, sizeof(Info));
        Info.usri1_name = (LPWSTR)User1;
        Info.usri1_password = (LPWSTR)L"Passw0rd!";
        Info.usri1_priv = USER_PRIV_USER;
        Info.usri1_flags = UF_SCRIPT | UF_NORMAL_ACCOUNT;
        Status = NetUserAdd(NULL, 1, (BYTE *)&Info, NULL);
        if (Status == ERROR_ACCESS_DENIED)
        {
            skip("Adding an account needs an administrator\n");
            return;
        }
        ok(Status == NERR_Success, "setup NetUserAdd failed with %lu\n", Status);
        if (Status != NERR_Success)
            return;
    }
    ok(AccountExists(User1), "setup: csa3t1 must be present\n");

    /*
     * /delete combined with property switches is a syntax error and must
     * not touch the account. Before the fix these combinations dereferenced
     * a NULL USER_INFO_4 pointer and crashed net.exe.
     */
    ExpectSyntaxError("user csa3t1 /delete /active:no", "delete + /active");
    ok(AccountExists(User1), "delete + /active: account must still exist\n");

    ExpectSyntaxError("user csa3t1 /delete /comment:xyz", "delete + /comment");
    ExpectSyntaxError("user csa3t1 /delete /times:all", "delete + /times");
    ExpectSyntaxError("user csa3t1 Passw0rd! /delete", "delete + positional password");
    ExpectSyntaxError("user csa3t1 /delete /random", "delete + /random");
    ok(AccountExists(User1), "after combinations: account must still exist\n");

    /* a plain /delete keeps working and actually removes the account */
    if (RunNet("user csa3t1 /delete", &Result))
    {
        ok(Result.ExitCode == 0,
           "plain delete: exit code 0 expected, got 0x%lx\n", Result.ExitCode);
    }
    ok(!AccountExists(User1), "plain delete: csa3t1 must be gone\n");

    /*
     * A validated switch in non-first position must parse its own value,
     * not the first switch's string. Windows 11 accepts
     * "/comment:multi /active:no" and applies both; before the parsing fix
     * the /active branch read the /add string and the command errored out.
     */
    if (RunNet("user csa3t2 Passw0rd! /add /comment:multi /active:no", &Result))
    {
        ok(Result.ExitCode == 0,
           "multi-switch add: exit code 0 expected, got 0x%lx\n", Result.ExitCode);
    }
    ok(AccountExists(User2), "multi-switch add: csa3t2 must be present\n");

    Status = NetUserGetInfo(NULL, User2, 2, (LPBYTE *)&Info2);
    ok(Status == NERR_Success && Info2 != NULL,
       "multi-switch add: level-2 query failed with %lu\n", Status);
    if (Status == NERR_Success && Info2 != NULL)
    {
        ok(Info2->usri2_comment != NULL && wcscmp(Info2->usri2_comment, L"multi") == 0,
           "multi-switch add: the comment must be stored\n");
        ok((Info2->usri2_flags & UF_ACCOUNTDISABLE) != 0,
           "multi-switch add: /active:no must be applied\n");
        NetApiBufferFree(Info2);
    }

    /* reversed order with a validated switch first is the preservation control */
    if (RunNet("user csa3t2 /active:yes /comment:second", &Result))
    {
        ok(Result.ExitCode == 0,
           "reversed modify: exit code 0 expected, got 0x%lx\n", Result.ExitCode);
    }

    DeleteSilently(User1);
    DeleteSilently(User2);
}
