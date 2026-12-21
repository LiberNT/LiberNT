/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for WINHTTP_OPTION_AUTOLOGON_POLICY on each handle type
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winhttp.h>

static BOOL
QueryPolicy(HINTERNET Handle, DWORD *Policy, DWORD *Error)
{
    DWORD Size = sizeof(*Policy);
    BOOL Result;

    *Policy = 0xdeadbeef;
    SetLastError(0xdeadbeef);
    Result = WinHttpQueryOption(Handle, WINHTTP_OPTION_AUTOLOGON_POLICY, Policy, &Size);
    *Error = Result ? 0 : GetLastError();
    if (Result)
        ok(Size == sizeof(*Policy), "the query returned size %lu\n", Size);
    return Result;
}

static BOOL
SetPolicy(HINTERNET Handle, DWORD Policy, DWORD Length, DWORD *Error)
{
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = WinHttpSetOption(Handle, WINHTTP_OPTION_AUTOLOGON_POLICY, &Policy, Length);
    *Error = Result ? 0 : GetLastError();
    return Result;
}

START_TEST(AutologonPolicy)
{
    HINTERNET Session, Connect, Request, Later;
    DWORD Policy, Error, Size;
    BOOL Result;

    Session = WinHttpOpen(L"LiberNT test", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    ok(Session != NULL, "WinHttpOpen failed, error %lu\n", GetLastError());
    if (!Session)
        return;

    Result = QueryPolicy(Session, &Policy, &Error);
    ok(Result, "querying the policy of a new session failed, error %lu\n", Error);
    ok(Policy == WINHTTP_AUTOLOGON_SECURITY_LEVEL_MEDIUM, "a new session has policy %lu\n", Policy);

    Size = 0;
    SetLastError(0xdeadbeef);
    Result = WinHttpQueryOption(Session, WINHTTP_OPTION_AUTOLOGON_POLICY, NULL, &Size);
    ok(!Result, "querying the policy without a buffer succeeded\n");
    ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "querying the policy without a buffer, error %lu\n", GetLastError());
    ok(Size == sizeof(DWORD), "querying the policy without a buffer returned size %lu\n", Size);

    Result = SetPolicy(Session, WINHTTP_AUTOLOGON_SECURITY_LEVEL_LOW, sizeof(WORD), &Error);
    ok(!Result, "setting the policy with a 2-byte buffer succeeded\n");
    ok(Error == ERROR_INSUFFICIENT_BUFFER, "setting the policy with a 2-byte buffer, error %lu\n", Error);
    Result = SetPolicy(Session, WINHTTP_AUTOLOGON_SECURITY_LEVEL_LOW, sizeof(DWORD) * 2, &Error);
    ok(!Result, "setting the policy with an 8-byte buffer succeeded\n");
    ok(Error == ERROR_INSUFFICIENT_BUFFER, "setting the policy with an 8-byte buffer, error %lu\n", Error);
    QueryPolicy(Session, &Policy, &Error);
    ok(Policy == WINHTTP_AUTOLOGON_SECURITY_LEVEL_MEDIUM, "a refused set changed the policy to %lu\n", Policy);

    Result = SetPolicy(Session, WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH, sizeof(DWORD), &Error);
    ok(Result, "setting the high policy on a session failed, error %lu\n", Error);
    QueryPolicy(Session, &Policy, &Error);
    ok(Policy == WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH, "the session has policy %lu after setting high\n", Policy);

    Connect = WinHttpConnect(Session, L"localhost", INTERNET_DEFAULT_HTTP_PORT, 0);
    ok(Connect != NULL, "WinHttpConnect failed, error %lu\n", GetLastError());
    if (!Connect)
    {
        WinHttpCloseHandle(Session);
        return;
    }

    Result = QueryPolicy(Connect, &Policy, &Error);
    ok(!Result, "querying the policy of a connection succeeded with %lu\n", Policy);
    ok(Error == ERROR_WINHTTP_INCORRECT_HANDLE_TYPE, "querying the policy of a connection, error %lu\n", Error);
    Result = SetPolicy(Connect, WINHTTP_AUTOLOGON_SECURITY_LEVEL_LOW, sizeof(DWORD), &Error);
    ok(!Result, "setting the policy on a connection succeeded\n");
    ok(Error == ERROR_WINHTTP_INCORRECT_HANDLE_TYPE, "setting the policy on a connection, error %lu\n", Error);

    Request = WinHttpOpenRequest(Connect, L"GET", L"/", NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    ok(Request != NULL, "WinHttpOpenRequest failed, error %lu\n", GetLastError());
    if (Request)
    {
        Result = QueryPolicy(Request, &Policy, &Error);
        ok(Result, "querying the policy of a request failed, error %lu\n", Error);
        ok(Policy == WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH, "the request has policy %lu\n", Policy);

        Result = SetPolicy(Request, WINHTTP_AUTOLOGON_SECURITY_LEVEL_LOW, sizeof(DWORD), &Error);
        ok(Result, "setting the low policy on a request failed, error %lu\n", Error);
        QueryPolicy(Request, &Policy, &Error);
        ok(Policy == WINHTTP_AUTOLOGON_SECURITY_LEVEL_LOW, "the request has policy %lu after setting low\n", Policy);
        QueryPolicy(Session, &Policy, &Error);
        ok(Policy == WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH, "setting the request changed the session to %lu\n", Policy);

        Result = SetPolicy(Session, WINHTTP_AUTOLOGON_SECURITY_LEVEL_MEDIUM, sizeof(DWORD), &Error);
        ok(Result, "setting the medium policy on a session failed, error %lu\n", Error);
        QueryPolicy(Request, &Policy, &Error);
        ok(Policy == WINHTTP_AUTOLOGON_SECURITY_LEVEL_LOW, "changing the session changed an open request to %lu\n", Policy);

        Later = WinHttpOpenRequest(Connect, L"GET", L"/", NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
        ok(Later != NULL, "WinHttpOpenRequest failed, error %lu\n", GetLastError());
        if (Later)
        {
            QueryPolicy(Later, &Policy, &Error);
            ok(Policy == WINHTTP_AUTOLOGON_SECURITY_LEVEL_MEDIUM, "a request opened after the session changed has policy %lu, not the session's\n", Policy);
            WinHttpCloseHandle(Later);
        }

        Result = SetPolicy(Request, 7, sizeof(DWORD), &Error);
        ok(!Result, "setting policy 7 on a request succeeded\n");
        ok(Error == ERROR_INVALID_PARAMETER, "setting policy 7 on a request, error %lu\n", Error);
        WinHttpCloseHandle(Request);
    }

    Result = SetPolicy(Session, 7, sizeof(DWORD), &Error);
    ok(!Result, "setting policy 7 on a session succeeded\n");
    ok(Error == ERROR_INVALID_PARAMETER, "setting policy 7 on a session, error %lu\n", Error);

    WinHttpCloseHandle(Connect);
    WinHttpCloseHandle(Session);
}
