/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Who can be made the owner of a private object
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

WINADVAPI BOOL WINAPI CreatePrivateObjectSecurityEx(PSECURITY_DESCRIPTOR, PSECURITY_DESCRIPTOR, PSECURITY_DESCRIPTOR *,
                                                    GUID *, BOOL, ULONG, HANDLE, PGENERIC_MAPPING);
WINADVAPI BOOL WINAPI SetPrivateObjectSecurityEx(SECURITY_INFORMATION, PSECURITY_DESCRIPTOR, PSECURITY_DESCRIPTOR *, ULONG,
                                                 PGENERIC_MAPPING, HANDLE);

static GENERIC_MAPPING Mapping = { STANDARD_RIGHTS_READ, STANDARD_RIGHTS_WRITE, STANDARD_RIGHTS_EXECUTE, STANDARD_RIGHTS_ALL };

static
BOOL
SetPrivilege(
    _In_ HANDLE Token,
    _In_ PCWSTR Name,
    _In_ BOOL Enable)
{
    TOKEN_PRIVILEGES Privileges = { 1 };

    Privileges.Privileges[0].Attributes = Enable ? SE_PRIVILEGE_ENABLED : 0;
    return LookupPrivilegeValueW(NULL, Name, &Privileges.Privileges[0].Luid) &&
           AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
}

static
VOID
CheckOwner(
    _In_ PCSTR Name,
    _In_ HANDLE Token,
    _In_ PSID User,
    _In_ PSID Owner,
    _In_ ULONG Flags,
    _In_ DWORD Changing,
    _In_ DWORD Creating)
{
    PSECURITY_DESCRIPTOR Object = NULL, Created = NULL;
    SECURITY_DESCRIPTOR Initial, Change;
    PSID Current = NULL;
    BOOL Defaulted, Result;
    DWORD Error;

    InitializeSecurityDescriptor(&Initial, SECURITY_DESCRIPTOR_REVISION);
    SetSecurityDescriptorOwner(&Initial, User, FALSE);
    SetSecurityDescriptorGroup(&Initial, User, FALSE);
    SetSecurityDescriptorDacl(&Initial, TRUE, NULL, FALSE);
    Result = CreatePrivateObjectSecurity(NULL, &Initial, &Object, FALSE, Token, &Mapping);
    ok(Result, "%s: the object with its own owner gave error %lu\n", Name, GetLastError());
    if (!Result) return;

    InitializeSecurityDescriptor(&Change, SECURITY_DESCRIPTOR_REVISION);
    SetSecurityDescriptorOwner(&Change, Owner, FALSE);
    SetLastError(ERROR_SUCCESS);
    Result = SetPrivateObjectSecurityEx(OWNER_SECURITY_INFORMATION, &Change, &Object, Flags, &Mapping, Token);
    Error = GetLastError();
    ok(Result == (Changing == ERROR_SUCCESS) && Error == Changing, "%s: the change gave %d, error %lu, expected %lu\n", Name,
       Result, Error, Changing);
    ok(GetSecurityDescriptorOwner(Object, &Current, &Defaulted), "%s: error %lu\n", Name, GetLastError());
    ok(Current != NULL && EqualSid(Current, Changing == ERROR_SUCCESS ? Owner : User), "%s: wrong owner after the change\n", Name);
    DestroyPrivateObjectSecurity(&Object);

    SetSecurityDescriptorOwner(&Initial, Owner, FALSE);
    SetLastError(ERROR_SUCCESS);
    Result = CreatePrivateObjectSecurityEx(NULL, &Initial, &Created, NULL, FALSE, Flags, Token, &Mapping);
    Error = GetLastError();
    ok(Result == (Creating == ERROR_SUCCESS) && (Result || Error == Creating), "%s: the creation gave %d, error %lu, expected %lu\n",
       Name, Result, Error, Creating);
    if (Result)
    {
        ok(GetSecurityDescriptorOwner(Created, &Current, &Defaulted), "%s: error %lu\n", Name, GetLastError());
        ok(Current != NULL && EqualSid(Current, Owner), "%s: wrong owner after the creation\n", Name);
        DestroyPrivateObjectSecurity(&Created);
    }
}

START_TEST(PrivateObjectOwner)
{
    static const struct
    {
        PCSTR Name;
        TOKEN_TYPE Type;
        SECURITY_IMPERSONATION_LEVEL Level;
    } Kinds[] =
    {
        { "primary", TokenPrimary, SecurityImpersonation },
        { "impersonation", TokenImpersonation, SecurityImpersonation },
        { "identification", TokenImpersonation, SecurityIdentification },
    };
    UCHAR UserBuffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE], Guests[SECURITY_MAX_SID_SIZE];
    PTOKEN_USER User = (PTOKEN_USER)UserBuffer;
    DWORD Size = sizeof(Guests);
    HANDLE Process, Token;
    CHAR Name[64];
    ULONG i;

    ok(CreateWellKnownSid(WinBuiltinGuestsSid, NULL, Guests, &Size), "CreateWellKnownSid: error %lu\n", GetLastError());
    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &Process), "OpenProcessToken: error %lu\n",
       GetLastError());
    ok(GetTokenInformation(Process, TokenUser, User, sizeof(UserBuffer), &Size), "TokenUser: error %lu\n", GetLastError());

    for (i = 0; i < ARRAYSIZE(Kinds); i++)
    {
        if (!DuplicateTokenEx(Process, TOKEN_QUERY | TOKEN_ADJUST_PRIVILEGES, NULL, Kinds[i].Level, Kinds[i].Type, &Token))
        {
            ok(FALSE, "%s: DuplicateTokenEx failed with %lu\n", Kinds[i].Name, GetLastError());
            continue;
        }
        if (!SetPrivilege(Token, L"SeRestorePrivilege", FALSE))
        {
            skip("%s: the account has no restore privilege\n", Kinds[i].Name);
            CloseHandle(Token);
            continue;
        }

        StringCchPrintfA(Name, ARRAYSIZE(Name), "%s, own", Kinds[i].Name);
        CheckOwner(Name, Token, User->User.Sid, User->User.Sid, 0, ERROR_SUCCESS, ERROR_SUCCESS);
        StringCchPrintfA(Name, ARRAYSIZE(Name), "%s, privilege off", Kinds[i].Name);
        CheckOwner(Name, Token, User->User.Sid, Guests, 0, ERROR_INVALID_OWNER, ERROR_INVALID_OWNER);
        StringCchPrintfA(Name, ARRAYSIZE(Name), "%s, privilege off, no owner check", Kinds[i].Name);
        CheckOwner(Name, Token, User->User.Sid, Guests, SEF_AVOID_OWNER_CHECK, ERROR_INVALID_OWNER, ERROR_SUCCESS);
        StringCchPrintfA(Name, ARRAYSIZE(Name), "%s, privilege off, no privilege check", Kinds[i].Name);
        CheckOwner(Name, Token, User->User.Sid, Guests, SEF_AVOID_PRIVILEGE_CHECK, ERROR_SUCCESS, ERROR_INVALID_OWNER);
        StringCchPrintfA(Name, ARRAYSIZE(Name), "%s, privilege off, neither check", Kinds[i].Name);
        CheckOwner(Name, Token, User->User.Sid, Guests, SEF_AVOID_OWNER_CHECK | SEF_AVOID_PRIVILEGE_CHECK, ERROR_SUCCESS,
                   ERROR_SUCCESS);
        ok(SetPrivilege(Token, L"SeRestorePrivilege", TRUE), "%s: error %lu\n", Kinds[i].Name, GetLastError());
        StringCchPrintfA(Name, ARRAYSIZE(Name), "%s, privilege on", Kinds[i].Name);
        CheckOwner(Name, Token, User->User.Sid, Guests, 0, ERROR_SUCCESS, ERROR_SUCCESS);
        CloseHandle(Token);
    }
    CloseHandle(Process);
}
