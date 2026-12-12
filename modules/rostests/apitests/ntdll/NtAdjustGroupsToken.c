/*
 * PROJECT:         ReactOS API tests
 * LICENSE:         GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:         Tests for the NtAdjustGroupsToken API
 * COPYRIGHT:       Copyright 2021 George Bișoc <george.bisoc@reactos.org>
 */

#include "precomp.h"

static
HANDLE
GetProcessToken(
    _In_ DWORD Access)
{
    BOOL Success;
    HANDLE Token;

    Success = OpenProcessToken(GetCurrentProcess(), Access, &Token);
    if (!Success)
    {
        skip("Failed to open the process' token (error code: %lu)!\n", GetLastError());
        return NULL;
    }

    return Token;
}

static
ULONG
GetGroupAttributes(
    _In_ HANDLE Token,
    _In_ PSID Sid)
{
    UCHAR Buffer[4096];
    PTOKEN_GROUPS Groups = (PTOKEN_GROUPS)Buffer;
    ULONG Length, Index;

    if (!GetTokenInformation(Token, TokenGroups, Groups, sizeof(Buffer), &Length))
        return 0xFFFFFFFF;

    for (Index = 0; Index < Groups->GroupCount; Index++)
    {
        if (EqualSid(Groups->Groups[Index].Sid, Sid))
            return Groups->Groups[Index].Attributes;
    }

    return 0xFFFFFFFF;
}

static
VOID
TestDenyOnly(VOID)
{
    SID_IDENTIFIER_AUTHORITY WorldAuthority = {SECURITY_WORLD_SID_AUTHORITY};
    SID_AND_ATTRIBUTES Disable;
    TOKEN_GROUPS Enable;
    HANDLE ProcessToken, Token;
    PSID World;
    ULONG Before, After;
    NTSTATUS Status;

    if (!AllocateAndInitializeSid(&WorldAuthority, 1, SECURITY_WORLD_RID, 0, 0, 0, 0, 0, 0, 0, &World))
    {
        skip("No Everyone SID (error %lu)\n", GetLastError());
        return;
    }

    ProcessToken = GetProcessToken(TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ADJUST_GROUPS);
    if (!ProcessToken)
    {
        FreeSid(World);
        return;
    }

    Disable.Sid = World;
    Disable.Attributes = 0;
    if (!CreateRestrictedToken(ProcessToken, 0, 1, &Disable, 0, NULL, 0, NULL, &Token))
    {
        skip("CreateRestrictedToken failed (error %lu)\n", GetLastError());
        CloseHandle(ProcessToken);
        FreeSid(World);
        return;
    }

    Before = GetGroupAttributes(Token, World);
    ok(Before != 0xFFFFFFFF && (Before & SE_GROUP_USE_FOR_DENY_ONLY) && !(Before & SE_GROUP_ENABLED),
       "Everyone in the restricted token has attributes 0x%lx\n", Before);

    Enable.GroupCount = 1;
    Enable.Groups[0].Sid = World;
    Enable.Groups[0].Attributes = SE_GROUP_ENABLED;
    Status = NtAdjustGroupsToken(Token, FALSE, &Enable, 0, NULL, NULL);
    ok_hex(Status, STATUS_CANT_ENABLE_DENY_ONLY);
    After = GetGroupAttributes(Token, World);
    ok(After == Before, "Everyone has attributes 0x%lx after enabling it, 0x%lx before\n", After, Before);

    Status = NtAdjustGroupsToken(Token, TRUE, NULL, 0, NULL, NULL);
    ok_hex(Status, STATUS_SUCCESS);
    After = GetGroupAttributes(Token, World);
    ok(After == Before, "Everyone has attributes 0x%lx after a reset, 0x%lx before\n", After, Before);

    CloseHandle(Token);
    CloseHandle(ProcessToken);
    FreeSid(World);
}

START_TEST(NtAdjustGroupsToken)
{
    HANDLE TokenHandle;
    NTSTATUS Status;

    /* Get the token from current process but with incorrect rights */
    TokenHandle = GetProcessToken(TOKEN_DUPLICATE);

    /* We give an invalid handle */
    Status = NtAdjustGroupsToken(NULL,
                                 TRUE,
                                 NULL,
                                 0,
                                 NULL,
                                 NULL);
    ok_hex(Status, STATUS_INVALID_HANDLE);

    /* We're trying to adjust the token's groups with wrong rights */
    Status = NtAdjustGroupsToken(TokenHandle,
                                 TRUE,
                                 NULL,
                                 0,
                                 NULL,
                                 NULL);
    ok_hex(Status, STATUS_ACCESS_DENIED);

    /* Close our handle and open a new one with right access right */
    CloseHandle(TokenHandle);
    TokenHandle = GetProcessToken(TOKEN_ADJUST_GROUPS);

    /* We don't give a list of groups to be adjusted in token */
    Status = NtAdjustGroupsToken(TokenHandle,
                                 FALSE,
                                 NULL,
                                 0,
                                 NULL,
                                 NULL);
    ok_hex(Status, STATUS_INVALID_PARAMETER);

    /* Reset the groups of an access token to default */
    Status = NtAdjustGroupsToken(TokenHandle,
                                 TRUE,
                                 NULL,
                                 0,
                                 NULL,
                                 NULL);
    ok_hex(Status, STATUS_SUCCESS);

    CloseHandle(TokenHandle);

    TestDenyOnly();
}
