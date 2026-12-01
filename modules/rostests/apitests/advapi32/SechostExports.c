/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test that sechost exports probed by GetProcAddress do not raise the stub exception
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <pseh/pseh2.h>

#define EXCEPTION_STUB_ENTRY 0x80000100

typedef DWORD (WINAPI *FN_I_QueryTagInformation)(PVOID, ULONG, PVOID);
typedef NTSTATUS (WINAPI *FN_LsaLookupUserAccountType)(PSID, PULONG);

START_TEST(SechostExports)
{
    FN_LsaLookupUserAccountType pLsaLookupUserAccountType;
    FN_I_QueryTagInformation pI_QueryTagInformation;
    BYTE UserBuffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    PTOKEN_USER User = (PTOKEN_USER)UserBuffer;
    DWORD Code, Error, Length;
    ULONG AccountType = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    HANDLE Token;
    HMODULE Sechost;

    Sechost = LoadLibraryW(L"sechost.dll");
    ok(Sechost != NULL, "sechost.dll not loaded: %lu\n", GetLastError());
    if (!Sechost)
        return;

    pI_QueryTagInformation = (FN_I_QueryTagInformation)GetProcAddress(Sechost, "I_QueryTagInformation");
    ok(pI_QueryTagInformation != NULL, "I_QueryTagInformation is not exported\n");
    if (pI_QueryTagInformation)
    {
        Code = 0;
        Error = ERROR_SUCCESS;
        _SEH2_TRY
        {
            Error = pI_QueryTagInformation(NULL, 1, NULL);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Code = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        ok_hex(Code, 0);
        ok(Error != ERROR_SUCCESS, "I_QueryTagInformation accepted a NULL query\n");
    }

    pLsaLookupUserAccountType = (FN_LsaLookupUserAccountType)GetProcAddress(Sechost, "LsaLookupUserAccountType");
    if (pLsaLookupUserAccountType &&
        OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
    {
        ok(GetTokenInformation(Token, TokenUser, User, sizeof(UserBuffer), &Length),
           "TokenUser query failed: %lu\n", GetLastError());
        CloseHandle(Token);

        Code = 0;
        _SEH2_TRY
        {
            Status = pLsaLookupUserAccountType(User->User.Sid, &AccountType);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Code = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        ok(Code != EXCEPTION_STUB_ENTRY, "LsaLookupUserAccountType is an unimplemented stub\n");
        trace("LsaLookupUserAccountType: exception 0x%lx, status 0x%lx, type %lu\n", Code, Status, AccountType);
    }
    else
    {
        trace("LsaLookupUserAccountType is not exported\n");
    }

    FreeLibrary(Sechost);
}
