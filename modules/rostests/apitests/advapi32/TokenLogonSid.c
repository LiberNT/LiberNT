/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the TokenLogonSid query of a token that has no logon SID
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

START_TEST(TokenLogonSid)
{
    UCHAR Buffer[512];
    PTOKEN_GROUPS Groups = (PTOKEN_GROUPS)Buffer;
    HANDLE Token = NULL;
    DWORD Size, i;
    BOOL Result;

    ok(ImpersonateAnonymousToken(GetCurrentThread()), "ImpersonateAnonymousToken failed %lu\n", GetLastError());
    ok(OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Token), "OpenThreadToken failed %lu\n", GetLastError());
    RevertToSelf();
    if (!Token)
        return;

    ok(GetTokenInformation(Token, TokenGroups, Buffer, sizeof(Buffer), &Size), "TokenGroups failed %lu\n", GetLastError());
    for (i = 0; i < Groups->GroupCount; i++)
        ok(!(Groups->Groups[i].Attributes & SE_GROUP_LOGON_ID), "group %lu is a logon SID\n", i);

    Size = 0xdead;
    SetLastError(0xdeadbeef);
    Result = GetTokenInformation(Token, TokenLogonSid, NULL, 0, &Size);
    ok(!Result, "TokenLogonSid size query succeeded\n");
    ok_err(ERROR_NOT_FOUND);
    ok(Size == 0xdead, "TokenLogonSid size %lu\n", Size);

    Size = 0xdead;
    SetLastError(0xdeadbeef);
    Result = GetTokenInformation(Token, TokenLogonSid, Buffer, sizeof(Buffer), &Size);
    ok(!Result, "TokenLogonSid query succeeded with %lu groups\n", Groups->GroupCount);
    ok_err(ERROR_NOT_FOUND);

    CloseHandle(Token);
}
