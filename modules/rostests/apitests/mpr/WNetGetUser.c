/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WNetGetUser names the account of a connected drive
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <uncshare.h>
#include <winnls.h>
#include <winnetwk.h>

static void CheckUser(LPCWSTR Name, DWORD Error, LPCWSTR Expected)
{
    WCHAR User[256];
    CHAR NameA[MAX_PATH], UserA[256], ExpectedA[256];
    DWORD Size, Result, Needed = (DWORD)wcslen(Expected) + 1;

    wcscpy(User, L"?");
    Size = _countof(User);
    Result = WNetGetUserW(Name, User, &Size);
    ok(Result == Error, "%ls: %lu, expected %lu\n", Name ? Name : L"(null)", Result, Error);
    ok(Size == _countof(User), "%ls: size %lu\n", Name ? Name : L"(null)", Size);
    if (Error == NO_ERROR)
    {
        ok(!wcscmp(User, Expected), "%ls: \"%ls\", expected \"%ls\"\n", Name ? Name : L"(null)", User, Expected);
        Size = Needed - 1;
        Result = WNetGetUserW(Name, User, &Size);
        ok(Result == ERROR_MORE_DATA && Size == Needed, "%ls: %lu, size %lu, expected %lu\n", Name ? Name : L"(null)", Result,
           Size, Needed);
        if (Name)
        {
            Size = Needed - 1;
            Result = WNetGetUserW(Name, NULL, &Size);
            ok(Result == ERROR_MORE_DATA && Size == Needed, "%ls: %lu, size %lu without a buffer\n", Name, Result, Size);
            Size = Needed;
            Result = WNetGetUserW(Name, NULL, &Size);
            ok(Result == NO_ERROR && Size == Needed, "%ls: %lu, size %lu without a buffer\n", Name, Result, Size);
        }
    }

    if (Name)
        WideCharToMultiByte(CP_ACP, 0, Name, -1, NameA, sizeof(NameA), NULL, NULL);
    WideCharToMultiByte(CP_ACP, 0, Expected, -1, ExpectedA, sizeof(ExpectedA), NULL, NULL);
    Size = sizeof(UserA);
    Result = WNetGetUserA(Name ? NameA : NULL, UserA, &Size);
    ok(Result == Error, "%ls: %lu, expected %lu\n", Name ? Name : L"(null)", Result, Error);
    if (Error == NO_ERROR && Result == NO_ERROR)
        ok(!strcmp(UserA, ExpectedA), "%ls: \"%s\", expected \"%s\"\n", Name ? Name : L"(null)", UserA, ExpectedA);
}

START_TEST(WNetGetUser)
{
    WCHAR Root[MAX_PATH], Name[MAX_PATH + 8], Server[MAX_PATH], Own[256], Account[64], Password[64], Local[] = L"Z:";
    DWORD Size = _countof(Own), Error;
    NETRESOURCEW Resource = { 0 };

    ok(GetUserNameW(Own, &Size), "GetUserNameW failed with %lu\n", GetLastError());
    CheckUser(NULL, NO_ERROR, Own);

    Local[0] = UncFreeLetter();
    if (Local[0] == UNICODE_NULL)
    {
        skip("No letter is free\n");
        return;
    }
    CheckUser(Local, ERROR_NOT_CONNECTED, L"");

    if (!UncHaveShare(Root, _countof(Root)) || !UncServer(Server, _countof(Server)))
        return;
    if (!GetEnvironmentVariableW(L"LNT_SMB_USER", Account, _countof(Account)) ||
        !GetEnvironmentVariableW(L"LNT_SMB_PASSWORD", Password, _countof(Password)))
    {
        skip("Set LNT_SMB_USER and LNT_SMB_PASSWORD to an account of the server\n");
        return;
    }
    WNetCancelConnection2W(Root, 0, TRUE);
    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpLocalName = Local;
    Resource.lpRemoteName = Root;
    Error = WNetAddConnection2W(&Resource, Password, Account, 0);
    ok(Error == NO_ERROR, "WNetAddConnection2W returned %lu\n", Error);
    if (Error != NO_ERROR)
        return;
    CheckUser(Local, NO_ERROR, Account);
    Local[0] = towlower(Local[0]);
    CheckUser(Local, NO_ERROR, Account);
    CheckUser(Root, ERROR_NOT_CONNECTED, L"");
    CheckUser(Server, ERROR_NOT_CONNECTED, L"");
    Error = WNetCancelConnection2W(Local, 0, TRUE);
    ok(Error == NO_ERROR, "WNetCancelConnection2W returned %lu\n", Error);
    CheckUser(Local, ERROR_NOT_CONNECTED, L"");

    Resource.lpLocalName = NULL;
    Error = WNetAddConnection2W(&Resource, Password, Account, 0);
    ok(Error == NO_ERROR, "WNetAddConnection2W returned %lu\n", Error);
    if (Error != NO_ERROR)
        return;
    CheckUser(Root, NO_ERROR, Account);
    wcscpy(Name, Root);
    CheckUser(_wcsupr(Name), NO_ERROR, Account);
    CheckUser(wcscat(Name, L"\\"), ERROR_NOT_CONNECTED, L"");
    CheckUser(wcscat(Name, L"folder"), ERROR_NOT_CONNECTED, L"");
    CheckUser(Server, ERROR_NOT_CONNECTED, L"");
    Error = WNetCancelConnection2W(Root, 0, TRUE);
    ok(Error == NO_ERROR, "WNetCancelConnection2W returned %lu\n", Error);
    CheckUser(Root, ERROR_NOT_CONNECTED, L"");
}
