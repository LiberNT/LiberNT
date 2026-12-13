/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for DsMakePasswordCredentials and DsFreePasswordCredentials
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <ntstatus.h>
#include <rpc.h>
#define SECURITY_WIN32
#include <sspi.h>
#include <ntdsapi.h>

static
VOID
CheckString(
    _In_ PCSTR What,
    _In_ PCSTR Field,
    _In_opt_ const unsigned short *Actual,
    _In_ ULONG Length,
    _In_opt_ PCWSTR Expected)
{
    if (!Expected)
    {
        ok(Actual == NULL && Length == 0, "%s: %s %p %lu\n", What, Field, Actual, Length);
        return;
    }
    ok(Actual != NULL && Length == wcslen(Expected) && !wcscmp((PCWSTR)Actual, Expected), "%s: %s [%ls] %lu\n",
       What, Field, Actual ? (PCWSTR)Actual : L"(null)", Length);
}

static
VOID
Check(
    _In_ PCSTR What,
    _In_opt_ PCWSTR User,
    _In_opt_ PCWSTR Domain,
    _In_opt_ PCWSTR Password)
{
    RPC_AUTH_IDENTITY_HANDLE Handle = (RPC_AUTH_IDENTITY_HANDLE)(ULONG_PTR)0x5555;
    SEC_WINNT_AUTH_IDENTITY_W *Identity;
    DWORD Error;

    Error = DsMakePasswordCredentialsW(User, Domain, Password, &Handle);
    ok(Error == ERROR_SUCCESS, "%s: %lu\n", What, Error);
    if (Error != ERROR_SUCCESS)
        return;
    Identity = Handle;
    ok(Identity != NULL, "%s: no identity\n", What);
    if (!Identity)
        return;
    CheckString(What, "user", Identity->User, Identity->UserLength, User);
    CheckString(What, "domain", Identity->Domain, Identity->DomainLength, Domain);
    CheckString(What, "password", Identity->Password, Identity->PasswordLength, Password);
    ok(Identity->Flags == SEC_WINNT_AUTH_IDENTITY_UNICODE, "%s: flags %lx\n", What, Identity->Flags);
    DsFreePasswordCredentials(Handle);
}

START_TEST(PasswordCredentials)
{
    RPC_AUTH_IDENTITY_HANDLE Handle;
    SEC_WINNT_AUTH_IDENTITY_W *Identity;
    DWORD Error;

    Check("all three", L"user", L"dom", L"pw");
    Check("no domain", L"user", NULL, L"pw");
    Check("no password", L"user", L"dom", NULL);
    Check("domain in the user name", L"dom\\user", NULL, L"pw");
    Check("principal name", L"user@dom.com", NULL, L"pw");
    Check("empty strings", L"", L"", L"");

    Handle = (RPC_AUTH_IDENTITY_HANDLE)(ULONG_PTR)0x5555;
    Error = DsMakePasswordCredentialsW(NULL, NULL, NULL, &Handle);
    ok(Error == ERROR_SUCCESS && Handle == NULL, "no credentials: %lu %p\n", Error, Handle);
    Handle = (RPC_AUTH_IDENTITY_HANDLE)(ULONG_PTR)0x5555;
    Error = DsMakePasswordCredentialsW(NULL, L"dom", L"pw", &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "no user: %lu\n", Error);
    ok(Handle == (RPC_AUTH_IDENTITY_HANDLE)(ULONG_PTR)0x5555, "no user: %p\n", Handle);
    Error = DsMakePasswordCredentialsW(L"user", L"dom", L"pw", NULL);
    ok(Error == (DWORD)STATUS_INVALID_PARAMETER, "no result: %lx\n", Error);

    Handle = NULL;
    Error = DsMakePasswordCredentialsA("user", "dom", "pw", &Handle);
    ok(Error == ERROR_SUCCESS && Handle != NULL, "ANSI: %lu %p\n", Error, Handle);
    if (Handle)
    {
        Identity = Handle;
        CheckString("ANSI", "user", Identity->User, Identity->UserLength, L"user");
        CheckString("ANSI", "domain", Identity->Domain, Identity->DomainLength, L"dom");
        CheckString("ANSI", "password", Identity->Password, Identity->PasswordLength, L"pw");
        ok(Identity->Flags == SEC_WINNT_AUTH_IDENTITY_UNICODE, "ANSI: flags %lx\n", Identity->Flags);
        DsFreePasswordCredentials(Handle);
    }
    DsFreePasswordCredentials(NULL);
}
