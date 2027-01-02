/*
 * PROJECT:     LiberNT Task Scheduler service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Identify callers and decide which tasks they can use
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <wchar.h>
#include <windows.h>
#include <ole2.h>
#include <rpc.h>
#include <sddl.h>
#include "taskaccess.h"

#define TASK_USER_RIGHTS (FILE_GENERIC_READ | DELETE)

HRESULT TaskAccessGetCaller(TASK_CALLER *Caller)
{
    BYTE Administrators[SECURITY_MAX_SID_SIZE];
    DWORD Size = sizeof(Administrators);
    BOOL Success;

    memset(Caller, 0, sizeof(*Caller));
    if (RpcImpersonateClient(NULL) != RPC_S_OK)
        return E_ACCESSDENIED;
    Success = OpenThreadToken(GetCurrentThread(), TOKEN_QUERY | TOKEN_IMPERSONATE, TRUE, &Caller->Token);
    RpcRevertToSelf();
    if (!Success)
        return E_ACCESSDENIED;
    if (CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, Administrators, &Size) &&
        CheckTokenMembership(Caller->Token, Administrators, &Caller->Administrator) &&
        GetTokenInformation(Caller->Token, TokenSessionId, &Caller->SessionId, sizeof(Caller->SessionId), &Size) &&
        GetTokenInformation(Caller->Token, TokenUser, &Caller->User, sizeof(Caller->User), &Size))
    {
        return S_OK;
    }
    TaskAccessFreeCaller(Caller);
    return E_ACCESSDENIED;
}

void TaskAccessFreeCaller(TASK_CALLER *Caller)
{
    if (Caller->Token != NULL)
        CloseHandle(Caller->Token);
    Caller->Token = NULL;
}

BOOL TaskAccessIsAdministrator(void)
{
    TASK_CALLER Caller;
    BOOL Administrator;

    if (FAILED(TaskAccessGetCaller(&Caller)))
        return FALSE;
    Administrator = Caller.Administrator;
    TaskAccessFreeCaller(&Caller);
    return Administrator;
}

BOOL TaskAccessIsPlainPath(const WCHAR *Path)
{
    SIZE_T Length;

    if (wcschr(Path, ':') != NULL)
        return FALSE;
    while (*Path)
    {
        Length = wcscspn(Path, L"\\/");
        if ((Length == 1 && Path[0] == '.') || (Length == 2 && Path[0] == '.' && Path[1] == '.'))
            return FALSE;
        Path += Length;
        if (*Path)
            Path++;
    }
    return TRUE;
}

HRESULT TaskAccessCheckFile(const TASK_CALLER *Caller, const WCHAR *Name, DWORD Access)
{
    HANDLE File;
    DWORD Error;

    if (Caller->Administrator)
        return S_OK;
    if (!ImpersonateLoggedOnUser(Caller->Token))
        return E_ACCESSDENIED;
    File = CreateFileW(Name, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                       FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    Error = GetLastError();
    RevertToSelf();
    if (File == INVALID_HANDLE_VALUE)
        return HRESULT_FROM_WIN32(Error);
    CloseHandle(File);
    return S_OK;
}

HRESULT TaskAccessCheckPath(const WCHAR *Path, const WCHAR *Name, DWORD Access)
{
    TASK_CALLER Caller;
    HRESULT hr;

    if (!TaskAccessIsPlainPath(Path))
        return E_INVALIDARG;
    hr = TaskAccessGetCaller(&Caller);
    if (SUCCEEDED(hr))
        hr = TaskAccessCheckFile(&Caller, Name, Access);
    TaskAccessFreeCaller(&Caller);
    return hr;
}

static HRESULT TaskAccessDescriptor(const TASK_CALLER *Caller, PSECURITY_DESCRIPTOR *Descriptor)
{
    WCHAR *User = NULL, Text[256];

    if (!ConvertSidToStringSidW(Caller->User.TokenUser.User.Sid, &User))
        return HRESULT_FROM_WIN32(GetLastError());
    _snwprintf(Text, ARRAYSIZE(Text), L"O:BAG:BAD:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;0x%x;;;%s)", TASK_USER_RIGHTS, User);
    Text[ARRAYSIZE(Text) - 1] = 0;
    LocalFree(User);
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Text, SDDL_REVISION_1, Descriptor, NULL))
        return HRESULT_FROM_WIN32(GetLastError());
    return S_OK;
}

HRESULT TaskAccessGrantFile(const TASK_CALLER *Caller, const WCHAR *Name)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    HRESULT hr;

    if (Caller->Administrator)
        return S_OK;
    hr = TaskAccessDescriptor(Caller, &Descriptor);
    if (hr == S_OK && !SetFileSecurityW(Name, OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION |
                                        PROTECTED_DACL_SECURITY_INFORMATION, Descriptor))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
    }
    LocalFree(Descriptor);
    return hr;
}

HRESULT TaskAccessGrantHandle(const TASK_CALLER *Caller, HANDLE File)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    HRESULT hr;

    if (Caller->Administrator)
        return S_OK;
    hr = TaskAccessDescriptor(Caller, &Descriptor);
    if (hr == S_OK && !SetKernelObjectSecurity(File, OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION |
                                               PROTECTED_DACL_SECURITY_INFORMATION, Descriptor))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
    }
    LocalFree(Descriptor);
    return hr;
}

HRESULT TaskAccessCreateFile(const WCHAR *Name, HANDLE *File)
{
    *File = CreateFileW(Name, GENERIC_WRITE | WRITE_DAC | WRITE_OWNER, 0, NULL, CREATE_NEW, 0, NULL);
    if (*File != INVALID_HANDLE_VALUE)
        return S_OK;
    if (GetLastError() == ERROR_FILE_EXISTS)
        return HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
    return HRESULT_FROM_WIN32(GetLastError());
}

HRESULT TaskAccessOpenFile(const TASK_CALLER *Caller, const WCHAR *Name, DWORD Access, HANDLE *File)
{
    HANDLE Authorized;
    DWORD Error;

    if (Caller->Administrator)
    {
        *File = CreateFileW(Name, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        return *File != INVALID_HANDLE_VALUE ? S_OK : HRESULT_FROM_WIN32(GetLastError());
    }
    if (!ImpersonateLoggedOnUser(Caller->Token))
        return E_ACCESSDENIED;
    Authorized = CreateFileW(Name, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                             FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    Error = GetLastError();
    RevertToSelf();
    if (Authorized == INVALID_HANDLE_VALUE)
        return HRESULT_FROM_WIN32(Error);
    *File = ReOpenFile(Authorized, GENERIC_WRITE, FILE_SHARE_DELETE, 0);
    Error = GetLastError();
    CloseHandle(Authorized);
    return *File != INVALID_HANDLE_VALUE ? S_OK : HRESULT_FROM_WIN32(Error);
}
