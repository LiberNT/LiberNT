/*
 *  ReactOS Services
 *  Copyright (C) 2015 ReactOS Team
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */
/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS Services
 * FILE:             base/services/wkssvc/rpcserver.c
 * PURPOSE:          Workstation service
 * PROGRAMMER:       Eric Kohl
 */

/* INCLUDES *****************************************************************/

#include "precomp.h"

#include "lmerr.h"
#include <lmuseflg.h>
#include "mapping_control.h"
#include "logon.h"
#include "mapping_client.h"
#include "mapping_record.h"

#ifndef USE_DISKDEV
#define USE_DISKDEV 0   /* lmuse.h: the IDL header defines the USE_INFO structs already */
#define USE_IPC 3
#define USE_WILDCARD ((DWORD)-1)
#define USE_LOCAL_PARMNUM 1
#define USE_REMOTE_PARMNUM 2
#define USE_USERNAME_PARMNUM 5
#endif

WINE_DEFAULT_DEBUG_CHANNEL(wkssvc);

/* FUNCTIONS *****************************************************************/

DWORD
WINAPI
RpcThreadRoutine(
    LPVOID lpParameter)
{
    RPC_STATUS Status;

    Status = RpcServerUseProtseqEpW(L"ncacn_np", 20, L"\\pipe\\wkssvc", NULL);
    if (Status != RPC_S_OK && Status != RPC_S_ALREADY_LISTENING)
    {
        ERR("RpcServerUseProtseqEpW() failed (Status %lx)\n", Status);
        return 0;
    }

    Status = RpcServerRegisterIf(wkssvc_v1_0_s_ifspec, NULL, NULL);
    if (Status != RPC_S_OK)
    {
        ERR("RpcServerRegisterIf() failed (Status %lx)\n", Status);
        return 0;
    }

    Status = RpcServerListen(1, RPC_C_LISTEN_MAX_CALLS_DEFAULT, FALSE);
    if (Status != RPC_S_OK && Status != RPC_S_ALREADY_LISTENING)
    {
        ERR("RpcServerListen() failed (Status %lx)\n", Status);
    }

    return 0;
}


void __RPC_FAR * __RPC_USER midl_user_allocate(SIZE_T len)
{
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, len);
}


void __RPC_USER midl_user_free(void __RPC_FAR * ptr)
{
    HeapFree(GetProcessHeap(), 0, ptr);
}


static
NET_API_STATUS
NetpGetClientLogonId(
    _Out_ PLUID LogonId)
{
    HANDLE ThreadToken = NULL;
    TOKEN_STATISTICS Statistics;
    ULONG Length;
    NTSTATUS NtStatus;
    NET_API_STATUS ApiStatus = NERR_Success;

    ApiStatus = RpcImpersonateClient(NULL);
    if (ApiStatus != NERR_Success)
        return ApiStatus;

    NtStatus = NtOpenThreadToken(NtCurrentThread(),
                                 TOKEN_QUERY,
                                 TRUE,
                                 &ThreadToken);
    if (!NT_SUCCESS(NtStatus))
    {
        ApiStatus = RtlNtStatusToDosError(NtStatus);
        goto done;
    }

    NtStatus = NtQueryInformationToken(ThreadToken,
                                       TokenStatistics,
                                       (PVOID)&Statistics,
                                       sizeof(Statistics),
                                       &Length);
    if (!NT_SUCCESS(NtStatus))
    {
        ApiStatus = RtlNtStatusToDosError(NtStatus);
        goto done;
    }

    TRACE("Client LUID: %lx\n", Statistics.AuthenticationId.LowPart);
    RtlCopyLuid(LogonId, &Statistics.AuthenticationId);

done:
    if (ThreadToken != NULL)
        NtClose(ThreadToken);

    RpcRevertToSelf();

    return ApiStatus;
}


/* Function 0 */
unsigned long
__stdcall
NetrWkstaGetInfo(
    _In_ WKSSVC_IDENTIFY_HANDLE ServerName,
    _In_ unsigned long Level,
    _Out_ LPWKSTA_INFO WkstaInfo)
{
    WCHAR szComputerName[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD dwComputerNameLength;
    LPCWSTR pszLanRoot = L"";
    PWKSTA_INFO_100 pWkstaInfo100 = NULL;
    PWKSTA_INFO_101 pWkstaInfo101 = NULL;
    PWKSTA_INFO_102 pWkstaInfo102 = NULL;
    PWKSTA_INFO_502 pWkstaInfo502 = NULL;
    LSA_OBJECT_ATTRIBUTES ObjectAttributes;
    LSA_HANDLE PolicyHandle;
    PPOLICY_PRIMARY_DOMAIN_INFO DomainInfo = NULL;
    ULONG LoggedOnUsers;
    NTSTATUS NtStatus;
    DWORD dwResult = NERR_Success;

    TRACE("NetrWkstaGetInfo level %lu\n", Level);

    dwComputerNameLength = MAX_COMPUTERNAME_LENGTH + 1;
    GetComputerNameW(szComputerName, &dwComputerNameLength);
    dwComputerNameLength++; /* include NULL terminator */

    ZeroMemory(&ObjectAttributes, sizeof(ObjectAttributes));
    NtStatus = LsaOpenPolicy(NULL,
                             &ObjectAttributes,
                             POLICY_VIEW_LOCAL_INFORMATION,
                             &PolicyHandle);
    if (NtStatus != STATUS_SUCCESS)
    {
        WARN("LsaOpenPolicy() failed (Status 0x%08lx)\n", NtStatus);
        return LsaNtStatusToWinError(NtStatus);
    }

    NtStatus = LsaQueryInformationPolicy(PolicyHandle,
                                         PolicyPrimaryDomainInformation,
                                         (PVOID*)&DomainInfo);

    LsaClose(PolicyHandle);

    if (NtStatus != STATUS_SUCCESS)
    {
        WARN("LsaQueryInformationPolicy() failed (Status 0x%08lx)\n", NtStatus);
        return LsaNtStatusToWinError(NtStatus);
    }

    if (Level == 102)
    {
        PLUID Sessions = NULL;
        ULONG SessionCount = 0;

        /* the count of logged-on users is the count of logon sessions; MSV1_0's enumeration
         * answers only on a trusted connection, which this service cannot open, so a refused
         * count never fails the query: the caller itself is one logged-on user */
        LoggedOnUsers = 1;
        NtStatus = LsaEnumerateLogonSessions(&SessionCount, &Sessions);
        if (NT_SUCCESS(NtStatus))
        {
            if (SessionCount != 0)
                LoggedOnUsers = SessionCount;
            LsaFreeReturnBuffer(Sessions);
        }
        else
        {
            WARN("LsaEnumerateLogonSessions() failed (Status 0x%08lx)\n", NtStatus);
        }
    }

    switch (Level)
    {
        case 100:
            pWkstaInfo100 = midl_user_allocate(sizeof(WKSTA_INFO_100));
            if (pWkstaInfo100 == NULL)
            {
                dwResult = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }

            pWkstaInfo100->wki100_platform_id = PLATFORM_ID_NT;

            pWkstaInfo100->wki100_computername = midl_user_allocate(dwComputerNameLength * sizeof(WCHAR));
            if (pWkstaInfo100->wki100_computername != NULL)
                wcscpy(pWkstaInfo100->wki100_computername, szComputerName);

            pWkstaInfo100->wki100_langroup = NetpCopyLsaUnicodeString(&DomainInfo->Name);

            pWkstaInfo100->wki100_ver_major = VersionInfo.dwMajorVersion;
            pWkstaInfo100->wki100_ver_minor = VersionInfo.dwMinorVersion;

            WkstaInfo->WkstaInfo100 = pWkstaInfo100;
            break;

        case 101:
            pWkstaInfo101 = midl_user_allocate(sizeof(WKSTA_INFO_101));
            if (pWkstaInfo101 == NULL)
            {
                dwResult = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }

            pWkstaInfo101->wki101_platform_id = PLATFORM_ID_NT;

            pWkstaInfo101->wki101_computername = midl_user_allocate(dwComputerNameLength * sizeof(WCHAR));
            if (pWkstaInfo101->wki101_computername != NULL)
                wcscpy(pWkstaInfo101->wki101_computername, szComputerName);

            pWkstaInfo101->wki101_langroup = NetpCopyLsaUnicodeString(&DomainInfo->Name);

            pWkstaInfo101->wki101_ver_major = VersionInfo.dwMajorVersion;
            pWkstaInfo101->wki101_ver_minor = VersionInfo.dwMinorVersion;

            pWkstaInfo101->wki101_lanroot = midl_user_allocate((wcslen(pszLanRoot) + 1) * sizeof(WCHAR));
            if (pWkstaInfo101->wki101_lanroot != NULL)
                wcscpy(pWkstaInfo101->wki101_lanroot, pszLanRoot);

            WkstaInfo->WkstaInfo101 = pWkstaInfo101;
            break;

        case 102:
            pWkstaInfo102 = midl_user_allocate(sizeof(WKSTA_INFO_102));
            if (pWkstaInfo102 == NULL)
            {
                dwResult = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }

            pWkstaInfo102->wki102_platform_id = PLATFORM_ID_NT;

            pWkstaInfo102->wki102_computername = midl_user_allocate(dwComputerNameLength * sizeof(WCHAR));
            if (pWkstaInfo102->wki102_computername != NULL)
                wcscpy(pWkstaInfo102->wki102_computername, szComputerName);

            pWkstaInfo102->wki102_langroup = NetpCopyLsaUnicodeString(&DomainInfo->Name);

            pWkstaInfo102->wki102_ver_major = VersionInfo.dwMajorVersion;
            pWkstaInfo102->wki102_ver_minor = VersionInfo.dwMinorVersion;

            pWkstaInfo102->wki102_lanroot = midl_user_allocate((wcslen(pszLanRoot) + 1) * sizeof(WCHAR));
            if (pWkstaInfo102->wki102_lanroot != NULL)
                wcscpy(pWkstaInfo102->wki102_lanroot, pszLanRoot);

            pWkstaInfo102->wki102_logged_on_users = LoggedOnUsers;

            WkstaInfo->WkstaInfo102 = pWkstaInfo102;
            break;

        case 502:
            pWkstaInfo502 = midl_user_allocate(sizeof(WKSTA_INFO_502));
            if (pWkstaInfo502 == NULL)
            {
                dwResult = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }

            CopyMemory(pWkstaInfo502, &WkstaInfo502, sizeof(WKSTA_INFO_502));

            WkstaInfo->WkstaInfo502 = pWkstaInfo502;
            break;

        default:
            FIXME("Level %lu unimplemented\n", Level);
            dwResult = ERROR_INVALID_LEVEL;
            break;
    }

    if (DomainInfo != NULL)
        LsaFreeMemory(DomainInfo);

    return dwResult;
}


/* Function 1 */
unsigned long
__stdcall
NetrWkstaSetInfo(
    WKSSVC_IDENTIFY_HANDLE ServerName,
    unsigned long Level,
    LPWKSTA_INFO WkstaInfo,
    unsigned long *ErrorParameter)
{
    DWORD dwErrParam = 0;
    DWORD dwResult = NERR_Success;

    TRACE("NetrWkstaSetInfo(%lu %p %p)\n",
          Level, WkstaInfo, ErrorParameter);

    switch (Level)
    {
        case 502:
            if (WkstaInfo->WkstaInfo502->wki502_keep_conn >= 1 && WkstaInfo->WkstaInfo502->wki502_keep_conn <= 65535)
            {
                WkstaInfo502.wki502_keep_conn = WkstaInfo->WkstaInfo502->wki502_keep_conn;
            }
            else
            {
                dwErrParam = WKSTA_KEEPCONN_PARMNUM;
                dwResult = ERROR_INVALID_PARAMETER;
            }

            if (dwResult == NERR_Success)
            {
                if (WkstaInfo->WkstaInfo502->wki502_max_cmds >= 50 && WkstaInfo->WkstaInfo502->wki502_max_cmds <= 65535)
                {
                    WkstaInfo502.wki502_max_cmds = WkstaInfo->WkstaInfo502->wki502_max_cmds;
                }
                else
                {
                    dwErrParam = WKSTA_MAXCMDS_PARMNUM;
                    dwResult = ERROR_INVALID_PARAMETER;
                }
            }

            if (dwResult == NERR_Success)
            {
                if (WkstaInfo->WkstaInfo502->wki502_sess_timeout >= 60 && WkstaInfo->WkstaInfo502->wki502_sess_timeout <= 65535)
                {
                    WkstaInfo502.wki502_sess_timeout = WkstaInfo->WkstaInfo502->wki502_sess_timeout;
                }
                else
                {
                    dwErrParam = WKSTA_SESSTIMEOUT_PARMNUM;
                    dwResult = ERROR_INVALID_PARAMETER;
                }
            }

            if (dwResult == NERR_Success)
            {
                if (WkstaInfo->WkstaInfo502->wki502_dormant_file_limit != 0)
                {
                    WkstaInfo502.wki502_dormant_file_limit = WkstaInfo->WkstaInfo502->wki502_dormant_file_limit;
                }
                else
                {
                    dwErrParam = WKSTA_DORMANTFILELIMIT_PARMNUM;
                    dwResult = ERROR_INVALID_PARAMETER;
                }
            }
            break;

        case 1013:
            if (WkstaInfo->WkstaInfo1013->wki1013_keep_conn >= 1 && WkstaInfo->WkstaInfo1013->wki1013_keep_conn <= 65535)
            {
                WkstaInfo502.wki502_keep_conn = WkstaInfo->WkstaInfo1013->wki1013_keep_conn;
            }
            else
            {
                dwErrParam = WKSTA_KEEPCONN_PARMNUM;
                dwResult = ERROR_INVALID_PARAMETER;
            }
            break;

        case 1018:
            if (WkstaInfo->WkstaInfo1018->wki1018_sess_timeout >= 60 && WkstaInfo->WkstaInfo1018->wki1018_sess_timeout <= 65535)
            {
                WkstaInfo502.wki502_sess_timeout = WkstaInfo->WkstaInfo1018->wki1018_sess_timeout;
            }
            else
            {
                dwErrParam = WKSTA_SESSTIMEOUT_PARMNUM;
                dwResult = ERROR_INVALID_PARAMETER;
            }
            break;

        case 1046:
            if (WkstaInfo->WkstaInfo1046->wki1046_dormant_file_limit != 0)
            {
                WkstaInfo502.wki502_dormant_file_limit = WkstaInfo->WkstaInfo1046->wki1046_dormant_file_limit;
            }
            else
            {
                dwErrParam = WKSTA_DORMANTFILELIMIT_PARMNUM;
                dwResult = ERROR_INVALID_PARAMETER;
            }
            break;

        default:
            ERR("Invalid Level %lu\n", Level);
            dwResult = ERROR_INVALID_LEVEL;
            break;
    }

    /* Save the workstation in the registry */
    if (dwResult == NERR_Success)
    {
        SaveWorkstationInfo(Level);

        /* FIXME: Notify the redirector */
    }

    if ((dwResult == ERROR_INVALID_PARAMETER) && (ErrorParameter != NULL))
        *ErrorParameter = dwErrParam;

    return dwResult;
}


/* Function 2 */
unsigned long
__stdcall
NetrWkstaUserEnum(
    WKSSVC_IDENTIFY_HANDLE ServerName,
    LPWKSTA_USER_ENUM_STRUCT UserInfo,
    unsigned long PreferredMaximumLength,
    unsigned long *TotalEntries,
    unsigned long *ResumeHandle)
{
    MSV1_0_ENUMUSERS_REQUEST EnumRequest;
    PMSV1_0_ENUMUSERS_RESPONSE EnumResponseBuffer = NULL;
    MSV1_0_GETUSERINFO_REQUEST UserInfoRequest;
    PMSV1_0_GETUSERINFO_RESPONSE UserInfoResponseBuffer = NULL;
    PMSV1_0_GETUSERINFO_RESPONSE *UserInfoArray = NULL;
    DWORD EnumResponseBufferSize = 0;
    DWORD UserInfoResponseBufferSize = 0;
    NTSTATUS Status, ProtocolStatus;
    ULONG i, start, count;
    PLUID pLogonId;
    PULONG pEnumHandle;
    DWORD dwResult = NERR_Success;

    PWKSTA_USER_INFO_0 pUserInfo0 = NULL;
    PWKSTA_USER_INFO_1 pUserInfo1 = NULL;

    TRACE("NetrWkstaUserEnum(%p %p 0x%lx %p %p)\n",
          ServerName, UserInfo, PreferredMaximumLength, TotalEntries, ResumeHandle);

    if (UserInfo->Level > 1)
    {
        ERR("Invalid Level %lu\n", UserInfo->Level);
        return ERROR_INVALID_LEVEL;
    }

    /* Enumerate all currently logged-on users */
    /* TODO: MSV1_0 answers MsV1_0EnumerateUsers and MsV1_0GetUserInfo only on a trusted connection, which this service cannot open */
    EnumRequest.MessageType = MsV1_0EnumerateUsers;
    Status = LsaCallAuthenticationPackage(LsaHandle,
                                          LsaAuthenticationPackage,
                                          &EnumRequest,
                                          sizeof(EnumRequest),
                                          (PVOID*)&EnumResponseBuffer,
                                          &EnumResponseBufferSize,
                                          &ProtocolStatus);

    TRACE("LsaCallAuthenticationPackage Status 0x%08lx ResponseBufferSize %lu\n", Status, EnumResponseBufferSize);
    if (!NT_SUCCESS(Status))
    {
        dwResult = RtlNtStatusToDosError(Status);
        goto done;
    }

    TRACE("LoggedOnUsers: %lu\n", EnumResponseBuffer->NumberOfLoggedOnUsers);
    TRACE("ResponseBuffer: 0x%p\n", EnumResponseBuffer);
    TRACE("LogonIds: 0x%p\n", EnumResponseBuffer->LogonIds);
    TRACE("EnumHandles: 0x%p\n", EnumResponseBuffer->EnumHandles);
    if (EnumResponseBuffer->NumberOfLoggedOnUsers > 0)
    {
        pLogonId = EnumResponseBuffer->LogonIds;
        pEnumHandle = EnumResponseBuffer->EnumHandles;
        TRACE("pLogonId: 0x%p\n", pLogonId);
        TRACE("pEnumHandle: 0x%p\n", pEnumHandle);

        UserInfoArray = RtlAllocateHeap(RtlGetProcessHeap(),
                                        HEAP_ZERO_MEMORY,
                                        EnumResponseBuffer->NumberOfLoggedOnUsers * sizeof(PMSV1_0_GETUSERINFO_RESPONSE));
        if (UserInfoArray == NULL)
        {
            dwResult = ERROR_NOT_ENOUGH_MEMORY;
            goto done;
        }

        for (i = 0; i < EnumResponseBuffer->NumberOfLoggedOnUsers; i++)
        {
            TRACE("Logon %lu: 0x%08lx  %lu\n", i, pLogonId->LowPart, *pEnumHandle);

            UserInfoRequest.MessageType = MsV1_0GetUserInfo;
            UserInfoRequest.LogonId = *pLogonId;
            Status = LsaCallAuthenticationPackage(LsaHandle,
                                                  LsaAuthenticationPackage,
                                                  &UserInfoRequest,
                                                  sizeof(UserInfoRequest),
                                                  (PVOID*)&UserInfoResponseBuffer,
                                                  &UserInfoResponseBufferSize,
                                                  &ProtocolStatus);
            TRACE("LsaCallAuthenticationPackage:MsV1_0GetUserInfo Status 0x%08lx ResponseBufferSize %lu\n", Status, UserInfoResponseBufferSize);
            if (!NT_SUCCESS(Status))
            {
                dwResult = RtlNtStatusToDosError(Status);
                goto done;
            }

            UserInfoArray[i] = UserInfoResponseBuffer;

            TRACE("UserName: %wZ\n", &UserInfoArray[i]->UserName);
            TRACE("LogonDomain: %wZ\n", &UserInfoArray[i]->LogonDomainName);
            TRACE("LogonServer: %wZ\n", &UserInfoArray[i]->LogonServer);

            pLogonId++;
            pEnumHandle++;
        }

        if (PreferredMaximumLength == MAX_PREFERRED_LENGTH)
        {
            start = 0;
            count = EnumResponseBuffer->NumberOfLoggedOnUsers;
        }
        else
        {
            FIXME("Calculate the start index and the number of matching array entries!");
            dwResult = ERROR_CALL_NOT_IMPLEMENTED;
            goto done;
        }

        switch (UserInfo->Level)
        {
            case 0:
                pUserInfo0 = midl_user_allocate(count * sizeof(WKSTA_USER_INFO_0));
                if (pUserInfo0 == NULL)
                {
                    ERR("\n");
                    dwResult = ERROR_NOT_ENOUGH_MEMORY;
                    break;
                }

                ZeroMemory(pUserInfo0, count * sizeof(WKSTA_USER_INFO_0));

                for (i = 0; i < 0 + count; i++) 
                {
                    pUserInfo0[i].wkui0_username = midl_user_allocate(UserInfoArray[start + i]->UserName.Length + sizeof(WCHAR));
                    if (pUserInfo0[i].wkui0_username == NULL)
                    {
                        ERR("\n");
                        dwResult = ERROR_NOT_ENOUGH_MEMORY;
                        break;
                    }

                    ZeroMemory(pUserInfo0[i].wkui0_username, UserInfoArray[start + i]->UserName.Length + sizeof(WCHAR));
                    CopyMemory(pUserInfo0[i].wkui0_username, UserInfoArray[start + i]->UserName.Buffer, UserInfoArray[start + i]->UserName.Length);
                }

                UserInfo->WkstaUserInfo.Level0.EntriesRead = count;
                UserInfo->WkstaUserInfo.Level0.Buffer = pUserInfo0;
                *TotalEntries = EnumResponseBuffer->NumberOfLoggedOnUsers;
                *ResumeHandle = 0;
                break;

            case 1:
                pUserInfo1 = midl_user_allocate(count * sizeof(WKSTA_USER_INFO_1));
                if (pUserInfo1 == NULL)
                {
                    ERR("\n");
                    dwResult = ERROR_NOT_ENOUGH_MEMORY;
                    break;
                }

                ZeroMemory(pUserInfo1, count * sizeof(WKSTA_USER_INFO_1));

                for (i = 0; i < 0 + count; i++) 
                {
                    pUserInfo1[i].wkui1_username = midl_user_allocate(UserInfoArray[start + i]->UserName.Length + sizeof(WCHAR));
                    if (pUserInfo1[i].wkui1_username == NULL)
                    {
                        ERR("\n");
                        dwResult = ERROR_NOT_ENOUGH_MEMORY;
                        break;
                    }

                    ZeroMemory(pUserInfo1[i].wkui1_username, UserInfoArray[start + i]->UserName.Length + sizeof(WCHAR));
                    CopyMemory(pUserInfo1[i].wkui1_username, UserInfoArray[start + i]->UserName.Buffer, UserInfoArray[start + i]->UserName.Length);

                    pUserInfo1[i].wkui1_logon_domain = midl_user_allocate(UserInfoArray[start + i]->LogonDomainName.Length + sizeof(WCHAR));
                    if (pUserInfo1[i].wkui1_logon_domain == NULL)
                    {
                        ERR("\n");
                        dwResult = ERROR_NOT_ENOUGH_MEMORY;
                        break;
                    }

                    ZeroMemory(pUserInfo1[i].wkui1_logon_domain, UserInfoArray[start + i]->LogonDomainName.Length + sizeof(WCHAR));
                    CopyMemory(pUserInfo1[i].wkui1_logon_domain, UserInfoArray[start + i]->LogonDomainName.Buffer, UserInfoArray[start + i]->LogonDomainName.Length);

                    // FIXME: wkui1_oth_domains

                    pUserInfo1[i].wkui1_logon_server = midl_user_allocate(UserInfoArray[start + i]->LogonServer.Length + sizeof(WCHAR));
                    if (pUserInfo1[i].wkui1_logon_server == NULL)
                    {
                        ERR("\n");
                        dwResult = ERROR_NOT_ENOUGH_MEMORY;
                        break;
                    }

                    ZeroMemory(pUserInfo1[i].wkui1_logon_server, UserInfoArray[start + i]->LogonServer.Length + sizeof(WCHAR));
                    CopyMemory(pUserInfo1[i].wkui1_logon_server, UserInfoArray[start + i]->LogonServer.Buffer, UserInfoArray[start + i]->LogonServer.Length);
                }

                UserInfo->WkstaUserInfo.Level1.EntriesRead = count;
                UserInfo->WkstaUserInfo.Level1.Buffer = pUserInfo1;
                *TotalEntries = EnumResponseBuffer->NumberOfLoggedOnUsers;
                *ResumeHandle = 0;
                break;

                break;
        }
    }
    else
    {
        if (UserInfo->Level == 0)
        {
            UserInfo->WkstaUserInfo.Level0.Buffer = NULL;
            UserInfo->WkstaUserInfo.Level0.EntriesRead = 0;
        }
        else
        {
            UserInfo->WkstaUserInfo.Level1.Buffer = NULL;
            UserInfo->WkstaUserInfo.Level1.EntriesRead = 0;
        }

        *TotalEntries = 0;
        dwResult = NERR_Success;
    }

done:
    if (UserInfoArray !=NULL)
    {

        for (i = 0; i < EnumResponseBuffer->NumberOfLoggedOnUsers; i++)
        {
            if (UserInfoArray[i]->UserName.Buffer != NULL)
                LsaFreeReturnBuffer(UserInfoArray[i]->UserName.Buffer);

            if (UserInfoArray[i]->LogonDomainName.Buffer != NULL)
                LsaFreeReturnBuffer(UserInfoArray[i]->LogonDomainName.Buffer);

            if (UserInfoArray[i]->LogonServer.Buffer != NULL)
                LsaFreeReturnBuffer(UserInfoArray[i]->LogonServer.Buffer);

            LsaFreeReturnBuffer(UserInfoArray[i]);
        }

        RtlFreeHeap(RtlGetProcessHeap(), 0, UserInfoArray);
    }

    if (EnumResponseBuffer != NULL)
        LsaFreeReturnBuffer(EnumResponseBuffer);

    return dwResult;
}


/* Function 3 */
unsigned long
__stdcall
NetrWkstaUserGetInfo(
    WKSSVC_IDENTIFY_HANDLE Unused,
    unsigned long Level,
    LPWKSTA_USER_INFO UserInfo)
{
    PSECURITY_LOGON_SESSION_DATA SessionData = NULL;
    NTSTATUS Status;
    LUID LogonId;
    PWKSTA_USER_INFO_0 pUserInfo0 = NULL;
    PWKSTA_USER_INFO_1 pUserInfo1 = NULL;
    PWKSTA_USER_INFO_1101 pUserInfo1101 = NULL;
    DWORD dwResult = NERR_Success;

    TRACE("NetrWkstaUserGetInfo(%s, %d, %p)\n", debugstr_w(Unused), Level, UserInfo);

    if (Unused != NULL)
        return ERROR_INVALID_PARAMETER;

    if (Level > 1 && Level != 1101)
        return ERROR_INVALID_LEVEL;

    if (Level != 1101)
    {
        dwResult = NetpGetClientLogonId(&LogonId);
        if (dwResult != NERR_Success)
        {
            ERR("NetpGetClientLogonId() failed (%u)\n", dwResult);
            return dwResult;
        }

        TRACE("LogonId: 0x%08lx\n", LogonId.LowPart);

        dwResult = RpcImpersonateClient(NULL);
        if (dwResult != RPC_S_OK)
            return dwResult;

        Status = LsaGetLogonSessionData(&LogonId, &SessionData);
        RpcRevertToSelf();
        TRACE("LsaGetLogonSessionData Status 0x%08lx\n", Status);
        if (!NT_SUCCESS(Status))
        {
            ERR("LsaGetLogonSessionData() failed (Status 0x%08lx)\n", Status);
            return RtlNtStatusToDosError(Status);
        }

        TRACE("UserName: %wZ\n", &SessionData->UserName);
        TRACE("LogonDomain: %wZ\n", &SessionData->LogonDomain);
        TRACE("LogonServer: %wZ\n", &SessionData->LogonServer);
    }

    switch (Level)
    {
        case 0:
            pUserInfo0 = midl_user_allocate(sizeof(WKSTA_USER_INFO_0));
            if (pUserInfo0 == NULL)
            {
                ERR("\n");
                dwResult = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }

            ZeroMemory(pUserInfo0, sizeof(WKSTA_USER_INFO_0));

            /* User Name */
            pUserInfo0->wkui0_username =
                midl_user_allocate(SessionData->UserName.Length + sizeof(WCHAR));
            if (pUserInfo0->wkui0_username == NULL)
            {
                ERR("\n");
                midl_user_free(pUserInfo0);
                dwResult = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }

            ZeroMemory(pUserInfo0->wkui0_username,
                       SessionData->UserName.Length + sizeof(WCHAR));
            CopyMemory(pUserInfo0->wkui0_username,
                       SessionData->UserName.Buffer,
                       SessionData->UserName.Length);

            UserInfo->UserInfo0 = pUserInfo0;
            break;

        case 1:
            pUserInfo1 = midl_user_allocate(sizeof(WKSTA_USER_INFO_1));
            if (pUserInfo1 == NULL)
            {
                ERR("\n");
                dwResult = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }

            ZeroMemory(pUserInfo1, sizeof(WKSTA_USER_INFO_1));

            /* User Name */
            pUserInfo1->wkui1_username =
                midl_user_allocate(SessionData->UserName.Length + sizeof(WCHAR));
            if (pUserInfo1->wkui1_username == NULL)
            {
                ERR("\n");
                midl_user_free(pUserInfo1);
                dwResult = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }

            ZeroMemory(pUserInfo1->wkui1_username,
                       SessionData->UserName.Length + sizeof(WCHAR));
            CopyMemory(pUserInfo1->wkui1_username,
                       SessionData->UserName.Buffer,
                       SessionData->UserName.Length);

            /* Logon Domain Name */
            pUserInfo1->wkui1_logon_domain =
                midl_user_allocate(SessionData->LogonDomain.Length + sizeof(WCHAR));
            if (pUserInfo1->wkui1_logon_domain == NULL)
            {
                ERR("\n");
                midl_user_free(pUserInfo1->wkui1_username);
                midl_user_free(pUserInfo1);
                dwResult = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }

            ZeroMemory(pUserInfo1->wkui1_logon_domain,
                       SessionData->LogonDomain.Length + sizeof(WCHAR));
            CopyMemory(pUserInfo1->wkui1_logon_domain,
                       SessionData->LogonDomain.Buffer,
                       SessionData->LogonDomain.Length);

            pUserInfo1->wkui1_oth_domains = midl_user_allocate(sizeof(WCHAR));
            if (pUserInfo1->wkui1_oth_domains == NULL)
            {
                ERR("\n");
                midl_user_free(pUserInfo1->wkui1_username);
                midl_user_free(pUserInfo1->wkui1_logon_domain);
                midl_user_free(pUserInfo1);
                dwResult = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }

            pUserInfo1->wkui1_oth_domains[0] = UNICODE_NULL;

            /* Logon Server */
            pUserInfo1->wkui1_logon_server =
                midl_user_allocate(SessionData->LogonServer.Length + sizeof(WCHAR));
            if (pUserInfo1->wkui1_logon_server == NULL)
            {
                ERR("\n");
                midl_user_free(pUserInfo1->wkui1_username);
                midl_user_free(pUserInfo1->wkui1_logon_domain);
                midl_user_free(pUserInfo1->wkui1_oth_domains);
                midl_user_free(pUserInfo1);
                dwResult = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }

            ZeroMemory(pUserInfo1->wkui1_logon_server,
                       SessionData->LogonServer.Length + sizeof(WCHAR));
            CopyMemory(pUserInfo1->wkui1_logon_server,
                       SessionData->LogonServer.Buffer,
                       SessionData->LogonServer.Length);

            UserInfo->UserInfo1 = pUserInfo1;
            break;

        case 1101:
            pUserInfo1101 = midl_user_allocate(sizeof(WKSTA_USER_INFO_1101));
            if (pUserInfo1101 == NULL)
            {
                ERR("Failed to allocate WKSTA_USER_INFO_1101\n");
                dwResult = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }

            ZeroMemory(pUserInfo1101, sizeof(WKSTA_USER_INFO_1101));

            pUserInfo1101->wkui1101_oth_domains = midl_user_allocate(sizeof(WCHAR));
            if (pUserInfo1101->wkui1101_oth_domains == NULL)
            {
                ERR("Failed to allocate wkui1101_oth_domains\n");
                midl_user_free(pUserInfo1101);
                dwResult = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }

            pUserInfo1101->wkui1101_oth_domains[0] = UNICODE_NULL;

            UserInfo->UserInfo1101 = pUserInfo1101;
            break;

        default:
            ERR("\n");
            dwResult = ERROR_INVALID_LEVEL;
            break;
    }

    if (SessionData)
        LsaFreeReturnBuffer(SessionData);

    return dwResult;
}


/* Function 4 */
unsigned long
__stdcall
NetrWkstaUserSetInfo(
    WKSSVC_IDENTIFY_HANDLE Unused,
    unsigned long Level,
    LPWKSTA_USER_INFO UserInfo,
    unsigned long *ErrorParameter)
{
    UNIMPLEMENTED;
    return 0;
}


/* Function 5 */
unsigned long
__stdcall
NetrWkstaTransportEnum(
    WKSSVC_IDENTIFY_HANDLE ServerName,
    LPWKSTA_TRANSPORT_ENUM_STRUCT TransportInfo,
    unsigned long PreferredMaximumLength,
    unsigned long* TotalEntries,
    unsigned long *ResumeHandle)
{
    UNIMPLEMENTED;
    return 0;
}


/* Function 6 */
unsigned long
__stdcall
NetrWkstaTransportAdd(
    WKSSVC_IDENTIFY_HANDLE ServerName,
    unsigned long Level,
    LPWKSTA_TRANSPORT_INFO_0 TransportInfo,
    unsigned long *ErrorParameter)
{
    UNIMPLEMENTED;
    return 0;
}


/* Function 7 */
unsigned long
__stdcall
NetrWkstaTransportDel(
    WKSSVC_IDENTIFY_HANDLE ServerName,
    wchar_t *TransportName,
    unsigned long ForceLevel)
{
    UNIMPLEMENTED;
    return 0;
}


/* ---- NetrUse*: the use list of the SMB client's engine over its control channel --------------- */

/* the reply of MAP/UNMAP as a NET_API_STATUS */
static
DWORD
WkstaUseStatus(PCWSTR Reply)
{
    DWORD Error;

    if (!SmbcCtlParseStatus(Reply, &Error))
        return ERROR_INVALID_DATA;
    return Error;
}

/* one control-channel command as the RPC client: the use table is the caller's, and the
 * control device is opened with the caller's token, not this service's own account */
static
DWORD
WkstaUseExecute(PCWSTR Request, PWSTR Reply, ULONG ReplySize, PULONG ReplyChars)
{
    RPC_STATUS RpcStatus;
    DWORD Error;

    RpcStatus = RpcImpersonateClient(NULL);
    if (RpcStatus != RPC_S_OK)
        return RpcStatus;
    Error = SmbcCtlExecute(Request, Reply, ReplySize, ReplyChars);
    RpcRevertToSelf();
    return Error;
}

static
DWORD
WkstaUseCommand(PCWSTR Request, PWSTR Reply)
{
    DWORD Error, ReplyChars;

    Error = WkstaUseExecute(Request, Reply, SMBC_CTL_PAYLOAD_CHARS + 1, &ReplyChars);
    if (Error != NO_ERROR)
        return Error;
    return WkstaUseStatus(Reply);
}

/* one string of a use record, allocated for the NDR stubs */
static
PWSTR
WkstaUseString(PCWSTR Text)
{
    PWSTR Copy;

    Copy = midl_user_allocate((wcslen(Text) + 1) * sizeof(WCHAR));
    if (Copy != NULL)
        wcscpy(Copy, Text);
    return Copy;
}

/* one line of the engine's list: <local>|<remote>|<user>|<flags>|<status>|<opens>|<connections> */
typedef struct _WKSTA_USE {
    WCHAR Local[SMBC_MAPPING_LOCAL_CHARS];
    WCHAR Remote[SMBC_MAPPING_REMOTE_CHARS];
    WCHAR User[SMBC_MAPPING_USER_CHARS];
    ULONG Status, Opens, Connections;
} WKSTA_USE, *PWKSTA_USE;

static
BOOL
WkstaUseParse(PWSTR Line, PWKSTA_USE Use)
{
    WCHAR *Fields[8];

    return SmbcCtlSplit(Line, Fields, ARRAYSIZE(Fields)) == 7 &&
           SmbcMappingCopy(Use->Local, ARRAYSIZE(Use->Local), Fields[0]) &&
           SmbcMappingCopy(Use->Remote, ARRAYSIZE(Use->Remote), Fields[1]) &&
           SmbcMappingCopy(Use->User, ARRAYSIZE(Use->User), Fields[2]) &&
           SmbcMappingGetDecimal(Fields[4], &Use->Status) &&
           SmbcMappingGetDecimal(Fields[5], &Use->Opens) &&
           SmbcMappingGetDecimal(Fields[6], &Use->Connections);
}

/* USE_IPC is a server's IPC$, everything else that the client connects holds files */
static
BOOL
WkstaUseIsPipes(PCWSTR Remote)
{
    size_t Length = wcslen(Remote);

    return Length > 5 && _wcsicmp(Remote + Length - 5, L"\\IPC$") == 0;
}

static
VOID
WkstaUseInfo1(const WKSTA_USE *Use, PUSE_INFO_1 Info)
{
    Info->ui1_local = WkstaUseString(Use->Local);
    Info->ui1_remote = WkstaUseString(Use->Remote);
    Info->ui1_password = NULL;
    Info->ui1_status = Use->Status;
    Info->ui1_asg_type = WkstaUseIsPipes(Use->Remote) ? USE_IPC : USE_DISKDEV;
    Info->ui1_refcount = Use->Opens;
    Info->ui1_usecount = Use->Connections;
}

/* an account without a domain is one of this computer, as Windows 11 tells it */
static
VOID
WkstaUseAccount(const WKSTA_USE *Use, PUSE_INFO_2 Info)
{
    WCHAR Domain[SMBC_MAPPING_USER_CHARS] = L"";
    PCWSTR User = wcschr(Use->User, L'\\');
    DWORD Length = ARRAYSIZE(Domain);

    if (User != NULL)
        CopyMemory(Domain, Use->User, (User - Use->User) * sizeof(WCHAR));
    else if (Use->User[0] != 0 && !GetComputerNameW(Domain, &Length))
        Domain[0] = 0;
    Info->ui2_username = WkstaUseString(User != NULL ? User + 1 : Use->User);
    Info->ui2_domainname = WkstaUseString(Domain);
}

/* the caller's own account opens the share; its error is the answer and undoes the use */
static
DWORD
WkstaUseCheckShare(PCWSTR Local, PCWSTR Remote)
{
    WCHAR Request[SMBC_MAPPING_REMOTE_CHARS + 32], Reply[SMBC_CTL_PAYLOAD_CHARS + 1];
    DWORD Error;

    if (WkstaUseIsPipes(Remote))
        return NO_ERROR;
    Error = RpcImpersonateClient(NULL);
    if (Error == RPC_S_OK)
    {
        if (GetFileAttributesW(Remote) == INVALID_FILE_ATTRIBUTES)
            Error = GetLastError();
        RpcRevertToSelf();
    }
    if (Error != NO_ERROR)
    {
        _snwprintf(Request, ARRAYSIZE(Request) - 1, L"%s|%s|1", SMBC_CTL_CMD_UNMAP, Local[0] != 0 ? Local : Remote);
        Request[ARRAYSIZE(Request) - 1] = 0;
        WkstaUseCommand(Request, Reply);
    }
    return Error;
}

/* the server is asked for the logon first, so that a refused account is the answer */
static
DWORD
WkstaUseLogOn(PCWSTR Remote, PCWSTR Domain, PCWSTR User, PCWSTR Password)
{
    WCHAR Request[SMBC_LOGON_SERVER_CHARS + SMBC_LOGON_USER_CHARS + SMBC_LOGON_PASSWORD_CHARS + 32];
    WCHAR Reply[SMBC_CTL_PAYLOAD_CHARS + 1], Server[SMBC_LOGON_SERVER_CHARS], Account[SMBC_LOGON_USER_CHARS];
    PCWSTR End = wcschr(Remote + 2, L'\\');
    DWORD Error, ReplyChars;
    INT Length;

    if (End == NULL || End - (Remote + 2) >= ARRAYSIZE(Server))
        return ERROR_BAD_NETPATH;
    CopyMemory(Server, Remote + 2, (End - (Remote + 2)) * sizeof(WCHAR));
    Server[End - (Remote + 2)] = 0;
    if (User != NULL)
    {
        Length = _snwprintf(Account, ARRAYSIZE(Account), L"%s%s%s", Domain != NULL ? Domain : L"",
                            Domain != NULL && Domain[0] != 0 ? L"\\" : L"", User);
        if (Length < 0 || Length >= ARRAYSIZE(Account))
            return ERROR_INVALID_PARAMETER;
    }
    if (SmbcLogonEncode(Server, User != NULL ? Account : NULL, Password, Request, ARRAYSIZE(Request)) == 0)
        return ERROR_INVALID_PARAMETER;
    Error = RpcImpersonateClient(NULL);
    if (Error == RPC_S_OK)
    {
        Error = SmbcCtlExecuteWait(Request, Reply, ARRAYSIZE(Reply), &ReplyChars, SMBC_LOGON_TIMEOUT_MS);
        RpcRevertToSelf();
    }
    SecureZeroMemory(Request, sizeof(Request));
    return Error != NO_ERROR ? Error : WkstaUseStatus(Reply);
}

/* Function 8 */
unsigned long
__stdcall
NetrUseAdd(
    WKSSVC_IMPERSONATE_HANDLE ServerName,
    unsigned long Level,
    LPUSE_INFO InfoStruct,
    unsigned long *ErrorParameter)
{
    WCHAR Request[SMBC_CTL_PAYLOAD_CHARS], Reply[SMBC_CTL_PAYLOAD_CHARS + 1];
    WCHAR Local[SMBC_MAPPING_LOCAL_CHARS], Remote[SMBC_MAPPING_REMOTE_CHARS];
    PCWSTR User = NULL, Domain = NULL;
    PUSE_INFO_1 Info;
    DWORD Error, BadParameter = 0;

    UNREFERENCED_PARAMETER(ServerName);
    if (Level == 0)
        return ERROR_INVALID_LEVEL;
    /* TODO: levels 3 to 5 of Windows 11 */
    if (Level > 2)
        BadParameter = PARM_ERROR_UNKNOWN;
    if (BadParameter == 0 && (InfoStruct == NULL || InfoStruct->UseInfo1 == NULL))
        return ERROR_INVALID_PARAMETER;
    if (BadParameter == 0)
    {
        Info = InfoStruct->UseInfo1;
        if (Level == 2)
        {
            Info = &InfoStruct->UseInfo2->ui2_useinfo;
            User = InfoStruct->UseInfo2->ui2_username;
            Domain = InfoStruct->UseInfo2->ui2_domainname;
            if (User != NULL && User[0] == 0)
                User = NULL;
        }
        if (Info->ui1_asg_type != USE_WILDCARD && Info->ui1_asg_type > USE_IPC)
            return NERR_BadAsgType;
        if (Info->ui1_remote == NULL || !SmbcMappingIsRemoteName(Info->ui1_remote))
            BadParameter = USE_REMOTE_PARMNUM;
        else if (Info->ui1_local != NULL && Info->ui1_local[0] != 0 &&
                 (!SmbcMappingIsLocalName(Info->ui1_local) || Info->ui1_local[1] != L':' ||
                  Info->ui1_asg_type != USE_DISKDEV))
            BadParameter = USE_LOCAL_PARMNUM;
        else if (User != NULL && (SmbcMappingStrLen(User) >= SMBC_MAPPING_USER_CHARS || wcschr(User, L'|') != NULL))
            BadParameter = USE_USERNAME_PARMNUM;
    }
    if (BadParameter != 0)
    {
        if (ErrorParameter != NULL)
            *ErrorParameter = BadParameter;
        return ERROR_INVALID_PARAMETER;
    }

    SmbcMappingNormalizeLocal(Info->ui1_local != NULL ? Info->ui1_local : L"", Local);
    SmbcMappingNormalizeRemote(Info->ui1_remote, Remote);
    Error = WkstaUseLogOn(Remote, Domain, User, Info->ui1_password);
    if (Error != NO_ERROR)
        return Error;
    _snwprintf(Request, ARRAYSIZE(Request) - 1, L"%s|%s|%s|%s|%lu", SMBC_CTL_CMD_MAP, Local, Remote,
               User != NULL ? User : L"", (ULONG)0);
    Request[ARRAYSIZE(Request) - 1] = 0;
    Error = WkstaUseCommand(Request, Reply);
    return Error != NO_ERROR ? Error : WkstaUseCheckShare(Local, Remote);
}


/* Function 9 */
unsigned long
__stdcall
NetrUseGetInfo(
    WKSSVC_IMPERSONATE_HANDLE ServerName,
    wchar_t *UseName,
    unsigned long Level,
    LPUSE_INFO InfoStruct)
{
    WCHAR Request[SMBC_MAPPING_REMOTE_CHARS + 32], Reply[SMBC_CTL_PAYLOAD_CHARS + 1];
    DWORD Error, ReplyChars;
    WKSTA_USE Use;

    UNREFERENCED_PARAMETER(ServerName);
    if (UseName == NULL || InfoStruct == NULL)
        return ERROR_INVALID_PARAMETER;
    if (Level != 0 && Level != 1 && Level != 2)
        return ERROR_INVALID_LEVEL;
    if ((!SmbcMappingIsLocalName(UseName) || UseName[0] == 0) && !SmbcMappingIsRemoteName(UseName))
        return NERR_UseNotFound;

    _snwprintf(Request, ARRAYSIZE(Request) - 1, L"%s|%s", SMBC_CTL_CMD_GET, UseName);
    Request[ARRAYSIZE(Request) - 1] = 0;
    Error = WkstaUseExecute(Request, Reply, ARRAYSIZE(Reply), &ReplyChars);
    if (Error != NO_ERROR)
        return Error;
    if (SmbcCtlParseStatus(Reply, &Error))
        return Error;
    if (!WkstaUseParse(Reply, &Use))
        return ERROR_INVALID_DATA;

    if (Level == 0)
    {
        PUSE_INFO_0 Info = midl_user_allocate(sizeof(USE_INFO_0));

        if (Info == NULL)
            return ERROR_NOT_ENOUGH_MEMORY;
        Info->ui0_local = WkstaUseString(Use.Local);
        Info->ui0_remote = WkstaUseString(Use.Remote);
        InfoStruct->UseInfo0 = Info;
    }
    else if (Level == 1)
    {
        PUSE_INFO_1 Info = midl_user_allocate(sizeof(USE_INFO_1));

        if (Info == NULL)
            return ERROR_NOT_ENOUGH_MEMORY;
        WkstaUseInfo1(&Use, Info);
        InfoStruct->UseInfo1 = Info;
    }
    else
    {
        PUSE_INFO_2 Info = midl_user_allocate(sizeof(USE_INFO_2));

        if (Info == NULL)
            return ERROR_NOT_ENOUGH_MEMORY;
        WkstaUseInfo1(&Use, &Info->ui2_useinfo);
        WkstaUseAccount(&Use, Info);
        InfoStruct->UseInfo2 = Info;
    }
    return NERR_Success;
}


/* Function 10 */
unsigned long
__stdcall
NetrUseDel(
    WKSSVC_IMPERSONATE_HANDLE ServerName,
    wchar_t *UseName,
    unsigned long ForceLevel)
{
    WCHAR Request[SMBC_MAPPING_REMOTE_CHARS + 32], Reply[SMBC_CTL_PAYLOAD_CHARS + 1];

    UNREFERENCED_PARAMETER(ServerName);
    if (UseName == NULL || ForceLevel > USE_LOTS_OF_FORCE)
        return ERROR_INVALID_PARAMETER;
    if ((!SmbcMappingIsLocalName(UseName) || UseName[0] == 0) && !SmbcMappingIsRemoteName(UseName))
        return NERR_UseNotFound;
    _snwprintf(Request, ARRAYSIZE(Request) - 1, L"%s|%s|%lu", SMBC_CTL_CMD_UNMAP, UseName,
               (ULONG)(ForceLevel == USE_LOTS_OF_FORCE));
    Request[ARRAYSIZE(Request) - 1] = 0;
    return WkstaUseCommand(Request, Reply);
}



/* every connection of the caller, read from the engine a page at a time */
static
DWORD
WkstaUseReadAll(PWKSTA_USE *Uses, PULONG Count)
{
    WCHAR Request[32], Reply[SMBC_CTL_PAYLOAD_CHARS + 1], *Line, *End, *Fields[2];
    ULONG Start = 0, Next, Capacity = 0;
    PWKSTA_USE Grown;
    DWORD Error, ReplyChars;

    *Uses = NULL;
    *Count = 0;
    for (;; Start = Next)
    {
        _snwprintf(Request, ARRAYSIZE(Request) - 1, L"%s|%lu", SMBC_CTL_CMD_LIST, Start);
        Request[ARRAYSIZE(Request) - 1] = 0;
        Error = WkstaUseExecute(Request, Reply, ARRAYSIZE(Reply), &ReplyChars);
        if (Error != NO_ERROR)
            break;
        Next = Start;
        for (Line = Reply; (End = wcsstr(Line, SMBC_CTL_LINE_END)) != NULL; Line = End + 2)
        {
            *End = 0;
            if (wcsncmp(Line, SMBC_CTL_REPLY_NEXT L"|", 5) == 0)
            {
                if (SmbcCtlSplit(Line, Fields, ARRAYSIZE(Fields)) == 2)
                    SmbcMappingGetDecimal(Fields[1], &Next);
                break;
            }
            if (*Count == Capacity)
            {
                Capacity = Capacity != 0 ? 2 * Capacity : 16;
                Grown = *Uses == NULL ? HeapAlloc(GetProcessHeap(), 0, Capacity * sizeof(*Grown))
                                      : HeapReAlloc(GetProcessHeap(), 0, *Uses, Capacity * sizeof(*Grown));
                if (Grown == NULL)
                {
                    Error = ERROR_NOT_ENOUGH_MEMORY;
                    goto done;
                }
                *Uses = Grown;
            }
            if (WkstaUseParse(Line, &(*Uses)[*Count]))
                (*Count)++;
        }
        if (Next <= Start)
            break;
    }
done:
    if (Error != NO_ERROR && *Uses != NULL)
    {
        HeapFree(GetProcessHeap(), 0, *Uses);
        *Uses = NULL;
        *Count = 0;
    }
    return Error;
}


/* Function 11: the whole list in one call, whatever PreferredMaximumLength says */
unsigned long
__stdcall
NetrUseEnum(
    WKSSVC_IDENTIFY_HANDLE ServerName,
    LPUSE_ENUM_STRUCT InfoStruct,
    unsigned long PreferredMaximumLength,
    unsigned long *TotalEntries,
    unsigned long *ResumeHandle)
{
    ULONG Index, Count, Size;
    PWKSTA_USE Uses;
    PVOID Buffer = NULL, Container;
    DWORD Error;

    UNREFERENCED_PARAMETER(ServerName);
    UNREFERENCED_PARAMETER(PreferredMaximumLength);
    UNREFERENCED_PARAMETER(ResumeHandle);
    if (InfoStruct == NULL || TotalEntries == NULL)
        return ERROR_INVALID_PARAMETER;
    switch (InfoStruct->Level)
    {
        case 0:
            Size = sizeof(USE_INFO_0);
            Container = InfoStruct->UseInfo.Level0;
            break;
        case 1:
            Size = sizeof(USE_INFO_1);
            Container = InfoStruct->UseInfo.Level1;
            break;
        case 2:
            Size = sizeof(USE_INFO_2);
            Container = InfoStruct->UseInfo.Level2;
            break;
        default:
            return ERROR_INVALID_LEVEL;
    }
    if (Container == NULL)
        return ERROR_INVALID_PARAMETER;

    Error = WkstaUseReadAll(&Uses, &Count);
    if (Error == NO_ERROR && Count != 0)
    {
        Buffer = midl_user_allocate(Count * Size);
        if (Buffer == NULL)
        {
            Error = ERROR_NOT_ENOUGH_MEMORY;
            Count = 0;
        }
    }
    for (Index = 0; Index < Count; Index++)
    {
        if (InfoStruct->Level == 0)
        {
            ((PUSE_INFO_0)Buffer)[Index].ui0_local = WkstaUseString(Uses[Index].Local);
            ((PUSE_INFO_0)Buffer)[Index].ui0_remote = WkstaUseString(Uses[Index].Remote);
        }
        else if (InfoStruct->Level == 1)
        {
            WkstaUseInfo1(&Uses[Index], &((PUSE_INFO_1)Buffer)[Index]);
        }
        else
        {
            PUSE_INFO_2 Info = &((PUSE_INFO_2)Buffer)[Index];

            WkstaUseInfo1(&Uses[Index], &Info->ui2_useinfo);
            WkstaUseAccount(&Uses[Index], Info);
        }
    }
    if (Uses != NULL)
        HeapFree(GetProcessHeap(), 0, Uses);

    if (InfoStruct->Level == 0)
    {
        InfoStruct->UseInfo.Level0->EntriesRead = Count;
        InfoStruct->UseInfo.Level0->Buffer = Buffer;
    }
    else if (InfoStruct->Level == 1)
    {
        InfoStruct->UseInfo.Level1->EntriesRead = Count;
        InfoStruct->UseInfo.Level1->Buffer = Buffer;
    }
    else
    {
        InfoStruct->UseInfo.Level2->EntriesRead = Count;
        InfoStruct->UseInfo.Level2->Buffer = Buffer;
    }
    *TotalEntries = Count;
    return Error;
}


/* Function 12 - Not used on wire */
unsigned long
__stdcall
NetrMessageBufferSend(void)
{
    TRACE("NetrMessageBufferSend()\n");
    return ERROR_NOT_SUPPORTED;
}


/* Function 13 */
unsigned long
__stdcall
NetrWorkstationStatisticsGet(
    WKSSVC_IDENTIFY_HANDLE ServerName,
    wchar_t *ServiceName,
    unsigned long Level,
    unsigned long Options,
    LPSTAT_WORKSTATION_0 *Buffer)
{
    SYSTEM_TIMEOFDAY_INFORMATION TimeOfDayInfo;
    PSTAT_WORKSTATION_0 pStatBuffer = NULL;
    NTSTATUS Status;

    TRACE("NetrWorkstationStatisticsGet(%p %p %lu 0x%lx %p)\n",
          ServerName, ServiceName, Level, Options, Buffer);

    if (Level != 0)
        return ERROR_INVALID_LEVEL;

    if (Options != 0)
        return ERROR_INVALID_PARAMETER;

    pStatBuffer = midl_user_allocate(sizeof(STAT_WORKSTATION_0));
    if (pStatBuffer == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;

    ZeroMemory(pStatBuffer, sizeof(STAT_WORKSTATION_0));

    /* Query the boot time */
    Status = NtQuerySystemInformation(SystemTimeOfDayInformation,
                                      &TimeOfDayInfo,
                                      sizeof(TimeOfDayInfo),
                                      NULL);
    if (NT_SUCCESS(Status))
    {
        ULONG Seconds = 0;
        if (RtlTimeToSecondsSince1970(&TimeOfDayInfo.BootTime, &Seconds))
        {
            pStatBuffer->StatisticsStartTime.u.HighPart = 0;
            pStatBuffer->StatisticsStartTime.u.LowPart = Seconds;
        }
    }

    // FIXME: Return the actual statistcs data!

    *Buffer = pStatBuffer;

    return NERR_Success;
}


/* Function 14 - Not used on wire */
unsigned long
__stdcall
NetrLogonDomainNameAdd(
    WKSSVC_IDENTIFY_HANDLE DomainName)
{
    TRACE("NetrLogonDomainNameAdd(%s)\n",
          debugstr_w(DomainName));
    return ERROR_NOT_SUPPORTED;
}


/* Function 15 - Not used on wire */
unsigned long
__stdcall
NetrLogonDomainNameDel(
    WKSSVC_IDENTIFY_HANDLE DomainName)
{
    TRACE("NetrLogonDomainNameDel(%s)\n",
          debugstr_w(DomainName));
    return ERROR_NOT_SUPPORTED;
}


/* Function 16 - Not used on wire */
unsigned long
__stdcall
NetrJoinDomain(void)
{
    TRACE("NetrJoinDomain()\n");
    return ERROR_NOT_SUPPORTED;
}


/* Function 17 - Not used on wire */
unsigned long
__stdcall
NetrUnjoinDomain(void)
{
    TRACE("NetrUnjoinDomain()\n");
    return ERROR_NOT_SUPPORTED;
}


/* Function 18 - Not used on wire */
unsigned long
__stdcall
NetrValidateName(void)
{
    TRACE("NetrValidateName()\n");
    return ERROR_NOT_SUPPORTED;
}


/* Function 19 - Not used on wire */
unsigned long
__stdcall
NetrRenameMachineInDomain(void)
{
    TRACE("NetrRenameMachineInDomain()\n");
    return ERROR_NOT_SUPPORTED;
}


/* Function 20 */
unsigned long
__stdcall
NetrGetJoinInformation(
    WKSSVC_IMPERSONATE_HANDLE ServerName,
    wchar_t **NameBuffer,
    PNETSETUP_JOIN_STATUS BufferType)
{
    TRACE("NetrGetJoinInformation(%p %p %p)\n",
          ServerName, NameBuffer, BufferType);

    if (NameBuffer == NULL)
        return ERROR_INVALID_PARAMETER;

    return NetpGetJoinInformation(NameBuffer,
                                  BufferType);
}


/* Function 21 - Not used on wire */
unsigned long
__stdcall
NetrGetJoinableOUs(void)
{
    TRACE("NetrGetJoinableOUs()\n");
    return ERROR_NOT_SUPPORTED;
}


/* Function 22 */
unsigned long
__stdcall
NetrJoinDomain2(
    handle_t RpcBindingHandle,
    wchar_t *ServerName,
    wchar_t *DomainNameParam,
    wchar_t *MachineAccountOU,
    wchar_t *AccountName,
    PJOINPR_ENCRYPTED_USER_PASSWORD Password,
    unsigned long Options)
{
    NET_API_STATUS status;

    FIXME("NetrJoinDomain2(%p %S %S %S %S %p 0x%lx)\n",
          RpcBindingHandle, ServerName, DomainNameParam, MachineAccountOU,
          AccountName, Password, Options);

    if (DomainNameParam == NULL)
        return ERROR_INVALID_PARAMETER;

    if (Options & NETSETUP_JOIN_DOMAIN)
    {
        FIXME("NetrJoinDomain2: NETSETUP_JOIN_DOMAIN is not supported yet!\n");
        status = ERROR_CALL_NOT_IMPLEMENTED;
    }
    else
    {
        status = NetpJoinWorkgroup(DomainNameParam);
    }

    return status;
}


/* Function 23 */
unsigned long
__stdcall
NetrUnjoinDomain2(
    handle_t RpcBindingHandle,
    wchar_t *ServerName,
    wchar_t *AccountName,
    PJOINPR_ENCRYPTED_USER_PASSWORD Password,
    unsigned long Options)
{
    UNIMPLEMENTED;
    return 0;
}


/* Function 24 */
unsigned long
__stdcall
NetrRenameMachineInDomain2(
    handle_t RpcBindingHandle,
    wchar_t *ServerName,
    wchar_t *MachineName,
    wchar_t *AccountName,
    PJOINPR_ENCRYPTED_USER_PASSWORD Password,
    unsigned long Options)
{
    UNIMPLEMENTED;
    return 0;
}


/* Function 25 */
unsigned long
__stdcall
NetrValidateName2(
    handle_t RpcBindingHandle,
    wchar_t *ServerName,
    wchar_t *NameToValidate,
    wchar_t *AccountName,
    PJOINPR_ENCRYPTED_USER_PASSWORD Password,
    NETSETUP_NAME_TYPE NameType)
{
    UNIMPLEMENTED;
    return 0;
}


/* Function 26 */
unsigned long
__stdcall
NetrGetJoinableOUs2(
    handle_t RpcBindingHandle,
    wchar_t *ServerName,
    wchar_t *DomainNameParam,
    wchar_t *AccountName,
    PJOINPR_ENCRYPTED_USER_PASSWORD Password,
    unsigned long* OUCount,
    wchar_t ***OUs)
{
    UNIMPLEMENTED;
    return 0;
}


/* Function 27 */
unsigned long
__stdcall
NetrAddAlternateComputerName(
    handle_t RpcBindingHandle,
    wchar_t *ServerName,
    wchar_t *AlternateName,
    wchar_t *DomainAccount,
    PJOINPR_ENCRYPTED_USER_PASSWORD EncryptedPassword,
    unsigned long Reserved)
{
    UNIMPLEMENTED;
    return 0;
}


/* Function 28 */
unsigned long
__stdcall
NetrRemoveAlternateComputerName(
    handle_t RpcBindingHandle,
    wchar_t *ServerName,
    wchar_t *AlternateName,
    wchar_t *DomainAccount,
    PJOINPR_ENCRYPTED_USER_PASSWORD EncryptedPassword,
    unsigned long Reserved)
{
    UNIMPLEMENTED;
    return 0;
}


/* Function 29 */
unsigned long
__stdcall
NetrSetPrimaryComputerName(
    handle_t RpcBindingHandle,
    wchar_t *ServerName,
    wchar_t *PrimaryName,
    wchar_t *DomainAccount,
    PJOINPR_ENCRYPTED_USER_PASSWORD EncryptedPassword,
    unsigned long Reserved)
{
    UNIMPLEMENTED;
    return 0;
}


/* Function 30 */
unsigned long
__stdcall
NetrEnumerateComputerNames(
    WKSSVC_IMPERSONATE_HANDLE ServerName,
    NET_COMPUTER_NAME_TYPE NameType,
    unsigned long Reserved,
    PNET_COMPUTER_NAME_ARRAY *ComputerNames)
{
    UNIMPLEMENTED;
    return 0;
}

/* EOF */
