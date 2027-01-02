/*
 * PROJECT:     LiberNT Event Log Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the access of callers to the event logs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "eventlog.h"
#include <sddl.h>

#define NDEBUG
#include <debug.h>

#define EVENTLOG_KEY L"SYSTEM\\CurrentControlSet\\Services\\EventLog\\"

static GENERIC_MAPPING LogMapping =
{
    STANDARD_RIGHTS_READ | ELF_LOGFILE_READ,
    STANDARD_RIGHTS_WRITE | ELF_LOGFILE_WRITE,
    STANDARD_RIGHTS_EXECUTE,
    STANDARD_RIGHTS_REQUIRED | ELF_LOGFILE_READ | ELF_LOGFILE_WRITE | ELF_LOGFILE_CLEAR
};

static const WCHAR ApplicationAccess[] =
    L"O:BAG:SYD:(A;;0xf0007;;;SY)(A;;0x7;;;BA)(A;;0x7;;;SO)(A;;0x3;;;IU)(A;;0x3;;;SU)(A;;0x3;;;S-1-5-3)(A;;0x3;;;S-1-5-33)(A;;0x1;;;S-1-5-32-573)";
static const WCHAR SystemAccess[] =
    L"O:BAG:SYD:(A;;0xf0007;;;SY)(A;;0x7;;;BA)(A;;0x3;;;BO)(A;;0x5;;;SO)(A;;0x1;;;IU)(A;;0x3;;;SU)(A;;0x1;;;S-1-5-3)(A;;0x2;;;S-1-5-33)(A;;0x1;;;S-1-5-32-573)";
static const WCHAR SecurityAccess[] =
    L"O:BAG:SYD:(A;;0xf0005;;;SY)(A;;0x5;;;BA)(A;;0x1;;;S-1-5-32-573)";

static PSECURITY_DESCRIPTOR
GetLogSecurity(PCWSTR LogName)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    PCWSTR Default = ApplicationAccess;
    WCHAR Key[MAX_PATH];
    PWSTR Custom = NULL;
    DWORD Size = 0;
    LONG Error;

    if (!_wcsicmp(LogName, L"Security"))
        Default = SecurityAccess;
    else if (!_wcsicmp(LogName, L"System"))
        Default = SystemAccess;

    if (SUCCEEDED(StringCchPrintfW(Key, ARRAYSIZE(Key), L"%s%s", EVENTLOG_KEY, LogName)) &&
        RegGetValueW(HKEY_LOCAL_MACHINE, Key, L"CustomSD", RRF_RT_REG_SZ, NULL, NULL, &Size) == ERROR_SUCCESS &&
        (Custom = HeapAlloc(GetProcessHeap(), 0, Size)) != NULL)
    {
        Error = RegGetValueW(HKEY_LOCAL_MACHINE, Key, L"CustomSD", RRF_RT_REG_SZ, NULL, Custom, &Size);
        if (Error == ERROR_SUCCESS &&
            !ConvertStringSecurityDescriptorToSecurityDescriptorW(Custom, SDDL_REVISION_1, &Descriptor, NULL))
        {
            DPRINT1("The CustomSD value of `%S' is not valid\n", LogName);
            Descriptor = NULL;
        }
        HeapFree(GetProcessHeap(), 0, Custom);
    }

    if (Descriptor == NULL &&
        !ConvertStringSecurityDescriptorToSecurityDescriptorW(Default, SDDL_REVISION_1, &Descriptor, NULL))
    {
        return NULL;
    }
    return Descriptor;
}

static HANDLE
OpenCallerToken(VOID)
{
    HANDLE Token;

    if (RpcImpersonateClient(NULL) != RPC_S_OK)
        return NULL;
    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Token))
        Token = NULL;
    RpcRevertToSelf();
    return Token;
}

NTSTATUS
ElfCheckBackupAccess(VOID)
{
    NTSTATUS Status = STATUS_ACCESS_DENIED;
    PTOKEN_PRIVILEGES Privileges = NULL;
    LUID Backup;
    HANDLE Token;
    DWORD Size = 0, Index;

    Token = OpenCallerToken();
    if (Token == NULL)
        return STATUS_ACCESS_DENIED;

    GetTokenInformation(Token, TokenPrivileges, NULL, 0, &Size);
    if (LookupPrivilegeValueW(NULL, L"SeBackupPrivilege", &Backup) &&
        (Privileges = HeapAlloc(GetProcessHeap(), 0, Size)) != NULL &&
        GetTokenInformation(Token, TokenPrivileges, Privileges, Size, &Size))
    {
        for (Index = 0; Index < Privileges->PrivilegeCount; Index++)
        {
            if (RtlEqualLuid(&Privileges->Privileges[Index].Luid, &Backup))
                Status = STATUS_SUCCESS;
        }
    }
    if (Privileges != NULL)
        HeapFree(GetProcessHeap(), 0, Privileges);
    CloseHandle(Token);
    return Status;
}

NTSTATUS
ElfCheckLogAccess(PLOGFILE LogFile,
                  ACCESS_MASK DesiredAccess,
                  PACCESS_MASK GrantedAccess)
{
    PRIVILEGE_SET Privileges;
    DWORD PrivilegesLength = sizeof(Privileges);
    PSECURITY_DESCRIPTOR Descriptor;
    BOOL Allowed = FALSE;
    HANDLE Token;

    *GrantedAccess = 0;

    Token = OpenCallerToken();
    if (Token == NULL)
        return STATUS_ACCESS_DENIED;

    Descriptor = GetLogSecurity(LogFile->LogName);
    if (Descriptor != NULL &&
        !AccessCheck(Descriptor, Token, MAXIMUM_ALLOWED, &LogMapping, &Privileges, &PrivilegesLength, GrantedAccess, &Allowed))
    {
        Allowed = FALSE;
    }
    LocalFree(Descriptor);
    CloseHandle(Token);

    if (!Allowed || (*GrantedAccess & DesiredAccess) != DesiredAccess)
    {
        *GrantedAccess = 0;
        return (DesiredAccess == ELF_LOGFILE_READ && !_wcsicmp(LogFile->LogName, L"Security")) ?
               STATUS_PRIVILEGE_NOT_HELD : STATUS_ACCESS_DENIED;
    }
    return STATUS_SUCCESS;
}
