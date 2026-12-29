/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Gives the linked token test the tokens of two logon sessions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <lm.h>
#include "SeLinkedPair.h"

#define TEST_USER L"LntPairTest"
#define TEST_PASSWORD L"Lnt!Pair#2026q"

START_TEST(SeLinkedPair)
{
    HANDLE Handles[SE_LINKED_TOKENS] = {NULL};
    USER_INFO_1 UserInfo = {0};
    NET_API_STATUS NetStatus;
    PVOID Previous;
    ULONG Index;

    NetUserDel(NULL, TEST_USER);
    UserInfo.usri1_name = TEST_USER;
    UserInfo.usri1_password = TEST_PASSWORD;
    UserInfo.usri1_priv = USER_PRIV_USER;
    UserInfo.usri1_flags = UF_SCRIPT | UF_DONT_EXPIRE_PASSWD;
    NetStatus = NetUserAdd(NULL, 1, (LPBYTE)&UserInfo, NULL);
    ok(NetStatus == NERR_Success, "NetUserAdd failed %lu\n", NetStatus);
    if (NetStatus != NERR_Success) return;

    for (Index = 0; Index < SE_LINKED_TOKENS; Index++)
        ok(LogonUserW(TEST_USER, L".", TEST_PASSWORD, LOGON32_LOGON_INTERACTIVE, LOGON32_PROVIDER_DEFAULT, &Handles[Index]), "LogonUserW failed %lu\n", GetLastError());

    if (Handles[SE_LINKED_FULL] && Handles[SE_LINKED_LIMITED])
    {
        Previous = NtCurrentTeb()->NtTib.ArbitraryUserPointer;
        NtCurrentTeb()->NtTib.ArbitraryUserPointer = Handles;
        KmtRunKernelTest("SeLinkedPairKM");
        NtCurrentTeb()->NtTib.ArbitraryUserPointer = Previous;
    }

    CloseHandle(Handles[SE_LINKED_FULL]);
    NetUserDel(NULL, TEST_USER);
}
