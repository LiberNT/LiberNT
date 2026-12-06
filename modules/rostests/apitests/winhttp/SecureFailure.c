/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test how WinHttpSendRequest reports a rejected server certificate
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winhttp.h>

static HINTERNET (WINAPI *pWinHttpOpen)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, DWORD);
static HINTERNET (WINAPI *pWinHttpConnect)(HINTERNET, LPCWSTR, INTERNET_PORT, DWORD);
static HINTERNET (WINAPI *pWinHttpOpenRequest)(HINTERNET, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR *, DWORD);
static BOOL (WINAPI *pWinHttpSetTimeouts)(HINTERNET, int, int, int, int);
static BOOL (WINAPI *pWinHttpSetOption)(HINTERNET, DWORD, LPVOID, DWORD);
static WINHTTP_STATUS_CALLBACK (WINAPI *pWinHttpSetStatusCallback)(HINTERNET, WINHTTP_STATUS_CALLBACK, DWORD, DWORD_PTR);
static BOOL (WINAPI *pWinHttpSendRequest)(HINTERNET, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR);
static BOOL (WINAPI *pWinHttpReceiveResponse)(HINTERNET, LPVOID);
static BOOL (WINAPI *pWinHttpQueryHeaders)(HINTERNET, DWORD, LPCWSTR, LPVOID, LPDWORD, LPDWORD);
static BOOL (WINAPI *pWinHttpCloseHandle)(HINTERNET);

/* A TLS handshake on an emulated processor can take many seconds, so every phase of a request gets a minute */
#define REQUEST_TIMEOUT 60000

typedef struct _FAILURE_STATE
{
    DWORD Calls;
    DWORD Flags;
    DWORD Length;
} FAILURE_STATE, *PFAILURE_STATE;

typedef struct _HOST_CASE
{
    PCWSTR Host;
    DWORD ExpectedFlag;
    DWORD IgnoreFlag;
    BOOL Rejected;
    DWORD RejectError;
    FAILURE_STATE RejectState;
    BOOL Accepted;
    DWORD AcceptError;
    DWORD AcceptStatus;
    FAILURE_STATE AcceptState;
} HOST_CASE, *PHOST_CASE;

static
VOID
CALLBACK
StatusCallback(
    HINTERNET Handle,
    DWORD_PTR Context,
    DWORD Status,
    PVOID Information,
    DWORD InformationLength)
{
    PFAILURE_STATE State = (PFAILURE_STATE)Context;

    if (Status != WINHTTP_CALLBACK_STATUS_SECURE_FAILURE || !State)
        return;
    State->Length = InformationLength;
    State->Calls++;
    State->Flags |= *(PDWORD)Information;
}

static
BOOL
SendSecure(
    PCWSTR Host,
    DWORD IgnoreFlags,
    PDWORD Error,
    PDWORD StatusCode,
    PFAILURE_STATE State)
{
    HINTERNET Session, Connect, Request;
    DWORD Size = sizeof(*StatusCode);
    BOOL Ret = FALSE;

    *Error = 0;
    *StatusCode = 0;
    RtlZeroMemory(State, sizeof(*State));
    State->Length = sizeof(DWORD);

    Session = pWinHttpOpen(L"LiberNT apitest", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    if (!Session)
    {
        *Error = GetLastError();
        return FALSE;
    }
    pWinHttpSetTimeouts(Session, REQUEST_TIMEOUT, REQUEST_TIMEOUT, REQUEST_TIMEOUT, REQUEST_TIMEOUT);
    Connect = pWinHttpConnect(Session, Host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    Request = Connect ? pWinHttpOpenRequest(Connect, L"GET", L"/", NULL, NULL, NULL, WINHTTP_FLAG_SECURE) : NULL;
    if (!Request)
        *Error = GetLastError();
    if (Request)
    {
        if (IgnoreFlags && !pWinHttpSetOption(Request, WINHTTP_OPTION_SECURITY_FLAGS, &IgnoreFlags, sizeof(IgnoreFlags)))
            *Error = GetLastError();
        pWinHttpSetStatusCallback(Request, StatusCallback, WINHTTP_CALLBACK_STATUS_SECURE_FAILURE, 0);
        Ret = !*Error && pWinHttpSendRequest(Request, NULL, 0, NULL, 0, 0, (DWORD_PTR)State) &&
              pWinHttpReceiveResponse(Request, NULL);
        if (!Ret && !*Error)
            *Error = GetLastError();
        else if (Ret)
            pWinHttpQueryHeaders(Request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL,
                                StatusCode, &Size, NULL);
        pWinHttpCloseHandle(Request);
    }
    if (Connect)
        pWinHttpCloseHandle(Connect);
    pWinHttpCloseHandle(Session);
    return Ret;
}

static
DWORD
WINAPI
HostThread(
    PVOID Parameter)
{
    PHOST_CASE Case = Parameter;
    DWORD StatusCode;

    Case->Rejected = !SendSecure(Case->Host, 0, &Case->RejectError, &StatusCode, &Case->RejectState);
    if (Case->IgnoreFlag)
        Case->Accepted = SendSecure(Case->Host, Case->IgnoreFlag, &Case->AcceptError, &Case->AcceptStatus,
                                    &Case->AcceptState);
    return 0;
}

static
VOID
CheckRejected(
    const HOST_CASE *Case)
{
    if (Case->RejectError == ERROR_WINHTTP_TIMEOUT)
    {
        skip("%ls: no answer within the timeout\n", Case->Host);
        return;
    }
    ok(Case->Rejected, "%ls: request succeeded\n", Case->Host);
    ok(Case->RejectError == ERROR_WINHTTP_SECURE_FAILURE, "%ls: error %lu\n", Case->Host, Case->RejectError);
    ok(Case->RejectState.Calls == 1, "%ls: %lu SECURE_FAILURE callbacks\n", Case->Host, Case->RejectState.Calls);
    ok(Case->RejectState.Flags == Case->ExpectedFlag, "%ls: SECURE_FAILURE flags %#lx\n", Case->Host,
       Case->RejectState.Flags);
    ok(Case->RejectState.Length == sizeof(DWORD), "%ls: SECURE_FAILURE length %lu\n", Case->Host,
       Case->RejectState.Length);

    if (!Case->IgnoreFlag)
        return;
    if (!Case->Accepted && Case->AcceptError == ERROR_WINHTTP_TIMEOUT)
    {
        skip("%ls: no answer within the timeout when ignoring %#lx\n", Case->Host, Case->IgnoreFlag);
        return;
    }
    ok(Case->Accepted, "%ls: ignoring %#lx failed with %lu\n", Case->Host, Case->IgnoreFlag, Case->AcceptError);
    ok(Case->AcceptStatus == HTTP_STATUS_OK, "%ls: status %lu\n", Case->Host, Case->AcceptStatus);
    ok(Case->AcceptState.Calls == 0, "%ls: %lu SECURE_FAILURE callbacks\n", Case->Host, Case->AcceptState.Calls);
}

#define LOAD(name) (p##name = (PVOID)GetProcAddress(Module, #name))

START_TEST(SecureFailure)
{
    HOST_CASE Cases[] =
    {
        { L"expired.badssl.com", WINHTTP_CALLBACK_STATUS_FLAG_CERT_DATE_INVALID, SECURITY_FLAG_IGNORE_CERT_DATE_INVALID },
        { L"untrusted-root.badssl.com", WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CA, SECURITY_FLAG_IGNORE_UNKNOWN_CA },
        { L"self-signed.badssl.com", WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CA, 0 },
        { L"wrong.host.badssl.com", WINHTTP_CALLBACK_STATUS_FLAG_CERT_CN_INVALID, SECURITY_FLAG_IGNORE_CERT_CN_INVALID },
    };
    HANDLE Threads[ARRAYSIZE(Cases)];
    DWORD Error, StatusCode;
    FAILURE_STATE State;
    HMODULE Module;
    ULONG i;

    Module = LoadLibraryW(L"winhttp.dll");
    ok(Module != NULL, "LoadLibrary failed with %lu\n", GetLastError());
    if (!Module)
        return;
    if (!LOAD(WinHttpOpen) || !LOAD(WinHttpConnect) || !LOAD(WinHttpOpenRequest) || !LOAD(WinHttpSetTimeouts) ||
        !LOAD(WinHttpSetOption) || !LOAD(WinHttpSetStatusCallback) || !LOAD(WinHttpSendRequest) ||
        !LOAD(WinHttpReceiveResponse) || !LOAD(WinHttpQueryHeaders) || !LOAD(WinHttpCloseHandle))
    {
        ok(FALSE, "winhttp export missing\n");
        FreeLibrary(Module);
        return;
    }

    /* TODO: the SECURE_FAILURE contract needs a local TLS server with rejected certificates, not external hosts */
    skip("SECURE_FAILURE needs a local TLS server with rejected certificates\n");
    FreeLibrary(Module);
    return;

    if (!SendSecure(L"badssl.com", 0, &Error, &StatusCode, &State))
    {
        skip("badssl.com is not reachable (%lu)\n", Error);
        FreeLibrary(Module);
        return;
    }
    ok(StatusCode == HTTP_STATUS_OK, "badssl.com: status %lu\n", StatusCode);
    ok(State.Calls == 0, "badssl.com: %lu SECURE_FAILURE callbacks\n", State.Calls);

    /* The hosts are independent and remote, so they are asked at the same time */
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Threads[i] = CreateThread(NULL, 0, HostThread, &Cases[i], 0, NULL);
        ok(Threads[i] != NULL, "CreateThread failed with %lu\n", GetLastError());
        if (!Threads[i])
            HostThread(&Cases[i]);
    }
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        if (!Threads[i])
            continue;
        ok(WaitForSingleObject(Threads[i], 10 * REQUEST_TIMEOUT) == WAIT_OBJECT_0, "%ls: no answer\n", Cases[i].Host);
        CloseHandle(Threads[i]);
    }
    for (i = 0; i < ARRAYSIZE(Cases); i++)
        CheckRejected(&Cases[i]);
    FreeLibrary(Module);
}
