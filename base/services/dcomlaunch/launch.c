/*
 * PROJECT:     LiberNT DCOM Server Process Launcher
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start of the services that serve COM classes
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#include <stdarg.h>
#include <stdio.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winsvc.h>
#include <sddl.h>
#include <objbase.h>
#include <rpc.h>
#include <ndk/rtlfuncs.h>
#include <comlaunch_s.h>

#define NDEBUG
#include <debug.h>

RPC_STATUS WINAPI I_RpcBindingInqLocalClientPID(RPC_BINDING_HANDLE ClientBinding, ULONG *ClientPID);

#define COM_RIGHTS_ALL (COM_RIGHTS_EXECUTE | COM_RIGHTS_EXECUTE_LOCAL | COM_RIGHTS_EXECUTE_REMOTE | \
                        COM_RIGHTS_ACTIVATE_LOCAL | COM_RIGHTS_ACTIVATE_REMOTE)

static DWORD
QueryRegistryValue(
    _In_ HKEY Key,
    _In_ PCWSTR ValueName,
    _In_ DWORD Flags,
    _Outptr_result_bytebuffer_(*Size) PVOID *Data,
    _Out_ PDWORD Size)
{
    DWORD Error, Length = 0;
    PVOID Buffer = NULL;

    *Data = NULL;
    *Size = 0;

    while ((Error = RegGetValueW(Key, NULL, ValueName, Flags, NULL, Buffer, &Length)) == ERROR_MORE_DATA ||
           (Error == ERROR_SUCCESS && Buffer == NULL))
    {
        if (Buffer != NULL)
            LocalFree(Buffer);
        Buffer = LocalAlloc(LMEM_FIXED, max(Length, sizeof(WCHAR)));
        if (Buffer == NULL)
            return ERROR_NOT_ENOUGH_MEMORY;
    }

    if (Error != ERROR_SUCCESS)
    {
        if (Buffer != NULL)
            LocalFree(Buffer);
        return Error;
    }

    *Data = Buffer;
    *Size = Length;
    return ERROR_SUCCESS;
}

static HKEY
OpenAppIdKey(
    _In_ const GUID *Clsid,
    _In_ REGSAM View)
{
    WCHAR ClassId[39], Path[64], *AppId;
    HKEY Classes, Key, Result = NULL;
    DWORD Size;

    StringFromGUID2(Clsid, ClassId, ARRAYSIZE(ClassId));
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Classes", 0, KEY_READ | View, &Classes) != ERROR_SUCCESS)
        return NULL;

    _snwprintf(Path, ARRAYSIZE(Path), L"CLSID\\%ls", ClassId);
    if (RegOpenKeyExW(Classes, Path, 0, KEY_READ | View, &Key) == ERROR_SUCCESS)
    {
        if (QueryRegistryValue(Key, L"AppID", RRF_RT_REG_SZ, (PVOID *)&AppId, &Size) == ERROR_SUCCESS)
        {
            if (wcslen(AppId) == ARRAYSIZE(ClassId) - 1)
            {
                _snwprintf(Path, ARRAYSIZE(Path), L"AppID\\%ls", AppId);
                if (RegOpenKeyExW(Classes, Path, 0, KEY_READ | View, &Result) != ERROR_SUCCESS)
                    Result = NULL;
            }
            LocalFree(AppId);
        }
        RegCloseKey(Key);
    }
    RegCloseKey(Classes);
    return Result;
}

static DWORD
QueryLaunchPermission(
    _In_ HKEY AppIdKey,
    _Outptr_ PSECURITY_DESCRIPTOR *Descriptor)
{
    DWORD Error, Size;
    HKEY Key;

    Error = QueryRegistryValue(AppIdKey, L"LaunchPermission", RRF_RT_REG_BINARY, Descriptor, &Size);
    if (Error == ERROR_FILE_NOT_FOUND)
    {
        Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Ole", 0, KEY_READ, &Key);
        if (Error == ERROR_SUCCESS)
        {
            Error = QueryRegistryValue(Key, L"DefaultLaunchPermission", RRF_RT_REG_BINARY, Descriptor, &Size);
            RegCloseKey(Key);
        }
    }

    if (Error == ERROR_FILE_NOT_FOUND)
    {
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"O:BAG:BAD:(A;;0x1f;;;BA)(A;;0x1f;;;SY)(A;;0x1f;;;IU)",
                                                                  SDDL_REVISION_1, Descriptor, NULL))
        {
            return GetLastError();
        }
        return ERROR_SUCCESS;
    }

    if (Error == ERROR_SUCCESS && !RtlValidRelativeSecurityDescriptor(*Descriptor, Size, 0))
    {
        LocalFree(*Descriptor);
        *Descriptor = NULL;
        Error = ERROR_INVALID_SECURITY_DESCR;
    }
    return Error;
}

static DWORD
GetRequiredLaunchRights(
    _In_ PSECURITY_DESCRIPTOR Descriptor)
{
    BOOL Present, Defaulted;
    PACL Dacl;
    DWORD Index;
    PACE_HEADER Ace;

    if (!GetSecurityDescriptorDacl(Descriptor, &Present, &Dacl, &Defaulted) || !Present || Dacl == NULL)
        return COM_RIGHTS_EXECUTE;

    for (Index = 0; Index < Dacl->AceCount; Index++)
    {
        if (GetAce(Dacl, Index, (PVOID *)&Ace) &&
            (Ace->AceType == ACCESS_ALLOWED_ACE_TYPE || Ace->AceType == ACCESS_DENIED_ACE_TYPE) &&
            (((PACCESS_ALLOWED_ACE)Ace)->Mask & COM_RIGHTS_ALL & ~COM_RIGHTS_EXECUTE))
        {
            return COM_RIGHTS_EXECUTE | COM_RIGHTS_EXECUTE_LOCAL;
        }
    }
    return COM_RIGHTS_EXECUTE;
}

static DWORD
CheckLaunchPermission(
    _In_ handle_t hBinding,
    _In_ HKEY AppIdKey)
{
    GENERIC_MAPPING Mapping = { COM_RIGHTS_EXECUTE, COM_RIGHTS_EXECUTE, COM_RIGHTS_ALL, COM_RIGHTS_ALL };
    PSECURITY_DESCRIPTOR Descriptor;
    PRIVILEGE_SET Privileges;
    DWORD Error, GrantedAccess, Size = sizeof(Privileges);
    BOOL Granted;
    HANDLE Token;

    Error = RpcImpersonateClient(hBinding);
    if (Error != RPC_S_OK)
        return Error;
    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Token))
        Error = GetLastError();
    RpcRevertToSelf();
    if (Error != ERROR_SUCCESS)
        return Error;

    Error = QueryLaunchPermission(AppIdKey, &Descriptor);
    if (Error == ERROR_SUCCESS)
    {
        if (!AccessCheck(Descriptor, Token, GetRequiredLaunchRights(Descriptor), &Mapping,
                         &Privileges, &Size, &GrantedAccess, &Granted))
        {
            Error = GetLastError();
        }
        else if (!Granted)
        {
            Error = ERROR_ACCESS_DENIED;
        }
        LocalFree(Descriptor);
    }
    CloseHandle(Token);
    return Error;
}

static DWORD
StartNamedService(
    _In_ PCWSTR ServiceName,
    _In_opt_ PCWSTR Parameters)
{
    SC_HANDLE Manager, Service;
    DWORD Error = ERROR_SUCCESS;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (Manager == NULL)
        return GetLastError();

    Service = OpenServiceW(Manager, ServiceName, SERVICE_START);
    if (Service == NULL)
    {
        Error = GetLastError();
    }
    else
    {
        if (!StartServiceW(Service, Parameters ? 1 : 0, Parameters ? &Parameters : NULL))
            Error = GetLastError();
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(Manager);

    return (Error == ERROR_SERVICE_ALREADY_RUNNING) ? ERROR_SUCCESS : Error;
}

HRESULT
__cdecl
ComLaunchStartService(
    _In_ handle_t hBinding,
    _In_ const GUID *Clsid)
{
    static const REGSAM Views[] = { 0, KEY_WOW64_32KEY };
    PWSTR ServiceName = NULL, Parameters = NULL;
    DWORD Error = ERROR_FILE_NOT_FOUND, Index, Size;
    ULONG ClientPid;
    HKEY AppIdKey = NULL;

    if (I_RpcBindingInqLocalClientPID(hBinding, &ClientPid) != RPC_S_OK)
        return E_ACCESSDENIED;

    for (Index = 0; Index < ARRAYSIZE(Views); Index++)
    {
        AppIdKey = OpenAppIdKey(Clsid, Views[Index]);
        if (AppIdKey == NULL)
            continue;
        Error = QueryRegistryValue(AppIdKey, L"LocalService", RRF_RT_REG_SZ, (PVOID *)&ServiceName, &Size);
        if (Error == ERROR_SUCCESS)
            break;
        RegCloseKey(AppIdKey);
        AppIdKey = NULL;
    }
    if (AppIdKey == NULL)
        return REGDB_E_CLASSNOTREG;

    Error = CheckLaunchPermission(hBinding, AppIdKey);
    if (Error == ERROR_SUCCESS)
    {
        if (QueryRegistryValue(AppIdKey, L"ServiceParameters", RRF_RT_REG_SZ, (PVOID *)&Parameters, &Size) != ERROR_SUCCESS)
            Parameters = NULL;
        Error = StartNamedService(ServiceName, (Parameters && Parameters[0]) ? Parameters : NULL);
        if (Parameters)
            LocalFree(Parameters);
    }
    RegCloseKey(AppIdKey);

    if (Error != ERROR_SUCCESS)
        DPRINT1("Service %S was not started for a COM class, error %lu\n", ServiceName, Error);
    LocalFree(ServiceName);

    return HRESULT_FROM_WIN32(Error);
}

VOID
StartLaunchServer(VOID)
{
    RPC_STATUS Status;

    Status = RpcServerUseProtseqEpW(COMLAUNCH_PROTSEQ, RPC_C_PROTSEQ_MAX_REQS_DEFAULT, COMLAUNCH_ENDPOINT, NULL);
    if (Status == RPC_S_OK)
    {
        Status = RpcServerRegisterIfEx(ComLaunch_v1_0_s_ifspec, NULL, NULL, RPC_IF_ALLOW_LOCAL_ONLY,
                                       RPC_C_LISTEN_MAX_CALLS_DEFAULT, NULL);
    }
    if (Status == RPC_S_OK)
    {
        Status = RpcServerListen(1, RPC_C_LISTEN_MAX_CALLS_DEFAULT, TRUE);
        if (Status == RPC_S_ALREADY_LISTENING)
            Status = RPC_S_OK;
    }
    if (Status != RPC_S_OK)
        DPRINT1("The COM launch interface did not start, status %lu\n", Status);
}

void __RPC_FAR * __RPC_USER midl_user_allocate(SIZE_T Length)
{
    return HeapAlloc(GetProcessHeap(), 0, Length);
}

void __RPC_USER midl_user_free(void __RPC_FAR *Pointer)
{
    HeapFree(GetProcessHeap(), 0, Pointer);
}
