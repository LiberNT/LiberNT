/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         NetAPI DLL
 * FILE:            reactos/dll/win32/netapi32/srvsvc.c
 * PURPOSE:         Server service interface code
 * PROGRAMMERS:     Eric Kohl <eric.kohl@reactos.org>
 */

/* INCLUDES ******************************************************************/

#include "netapi32.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <lmcons.h>
#include <stdlib.h>
#include <winerror.h>
#include "mapping_control.h"
#include "mapping_client.h"
#include "srvsvc_c.h"

/* lmshare.h's share types (it cannot be included here: srvsvc_c.h defines the same structs) */
#ifndef STYPE_DISKTREE
#define STYPE_DISKTREE  0
#define STYPE_PRINTQ    1
#define STYPE_DEVICE    2
#define STYPE_IPC       3
#define STYPE_SPECIAL   0x80000000
#endif
/* winerror.h of this tree has no ERROR_BAD_NET_PATH (53: the network path was not found) */
#ifndef ERROR_BAD_NET_PATH
#define ERROR_BAD_NET_PATH 53
#endif

WINE_DEFAULT_DEBUG_CHANNEL(netapi32);

/* FUNCTIONS *****************************************************************/

handle_t __RPC_USER
SRVSVC_HANDLE_bind(SRVSVC_HANDLE pszSystemName)
{
    handle_t hBinding = NULL;
    LPWSTR pszStringBinding;
    RPC_STATUS status;

    TRACE("SRVSVC_HANDLE_bind() called\n");

    status = RpcStringBindingComposeW(NULL,
                                      L"ncacn_np",
                                      (RPC_WSTR)pszSystemName,
                                      L"\\pipe\\srvsvc",
                                      NULL,
                                      &pszStringBinding);
    if (status)
    {
        TRACE("RpcStringBindingCompose returned 0x%x\n", status);
        return NULL;
    }

    /* Set the binding handle that will be used to bind to the server. */
    status = RpcBindingFromStringBindingW(pszStringBinding,
                                          &hBinding);
    if (status)
    {
        TRACE("RpcBindingFromStringBinding returned 0x%x\n", status);
    }

    status = RpcStringFreeW(&pszStringBinding);
    if (status)
    {
//        TRACE("RpcStringFree returned 0x%x\n", status);
    }

    return hBinding;
}


void __RPC_USER
SRVSVC_HANDLE_unbind(SRVSVC_HANDLE pszSystemName,
                     handle_t hBinding)
{
    RPC_STATUS status;

    TRACE("SRVSVC_HANDLE_unbind() called\n");

    status = RpcBindingFree(&hBinding);
    if (status)
    {
        TRACE("RpcBindingFree returned 0x%x\n", status);
    }
}


NET_API_STATUS
WINAPI
NetConnectionEnum(
    _In_ LMSTR servername,
    _In_ LMSTR qualifier,
    _In_ DWORD level,
    _Out_ LPBYTE *bufptr,
    _In_ DWORD prefmaxlen,
    _Out_ LPDWORD entriesread,
    _Out_ LPDWORD totalentries,
    _Inout_ LPDWORD resume_handle)
{
    CONNECT_ENUM_STRUCT EnumStruct;
    CONNECT_INFO_0_CONTAINER Level0Container = {0, NULL};
    CONNECT_INFO_1_CONTAINER Level1Container = {0, NULL};
    NET_API_STATUS status = 0;

    TRACE("NetConnectionEnum(%s %s %s %lu %p %lu %p %p %p)\n",
          debugstr_w(servername), debugstr_w(qualifier), level, bufptr,
          prefmaxlen, entriesread, totalentries, resume_handle);

    if (level > 1)
        return ERROR_INVALID_LEVEL;

    EnumStruct.Level = level;
    switch (level)
    {
        case 0:
            EnumStruct.ConnectInfo.Level0 = &Level0Container;
            break;

        case 1:
            EnumStruct.ConnectInfo.Level1 = &Level1Container;
            break;
    }

    RpcTryExcept
    {
        status = NetrConnectionEnum(servername,
                                    qualifier,
                                    &EnumStruct,
                                    prefmaxlen,
                                    totalentries,
                                    resume_handle);

        switch (level)
        {
            case 0:
                if (EnumStruct.ConnectInfo.Level0->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.ConnectInfo.Level0->Buffer;
                    *entriesread = EnumStruct.ConnectInfo.Level0->EntriesRead;
                }
                break;

            case 1:
                if (EnumStruct.ConnectInfo.Level1->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.ConnectInfo.Level1->Buffer;
                    *entriesread = EnumStruct.ConnectInfo.Level1->EntriesRead;
                }
                break;
        }
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetFileClose(
    _In_ LMSTR servername,
    _In_ DWORD fileid)
{
    NET_API_STATUS status = 0;

    TRACE("NetFileClose(%s %lu)\n",
          debugstr_w(servername), fileid);

    RpcTryExcept
    {
        status = NetrFileClose(servername,
                               fileid);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetFileEnum(
    _In_ LMSTR servername,
    _In_ LMSTR basepath,
    _In_ LMSTR username,
    _In_ DWORD level,
    _Out_ LPBYTE *bufptr,
    _In_ DWORD prefmaxlen,
    _Out_ LPDWORD entriesread,
    _Out_ LPDWORD totalentries,
    _Inout_ PDWORD_PTR resume_handle)
{
    FILE_ENUM_STRUCT EnumStruct;
    FILE_INFO_2_CONTAINER Level2Container = {0, NULL};
    FILE_INFO_3_CONTAINER Level3Container = {0, NULL};
    NET_API_STATUS status = 0;

    TRACE("NetFileEnum(%s %s %s %lu %p %lu %p %p %p)\n",
          debugstr_w(servername), debugstr_w(basepath), debugstr_w(username),
          level, bufptr, prefmaxlen, entriesread, totalentries, resume_handle);

    if (level != 2 && level != 3)
        return ERROR_INVALID_LEVEL;

    EnumStruct.Level = level;
    switch (level)
    {
        case 2:
            EnumStruct.FileInfo.Level2 = &Level2Container;
            break;

        case 3:
            EnumStruct.FileInfo.Level3 = &Level3Container;
            break;
    }

    RpcTryExcept
    {
        status = NetrFileEnum(servername,
                              basepath,
                              username,
                              &EnumStruct,
                              prefmaxlen,
                              totalentries,
                              (PDWORD)resume_handle);

        switch (level)
        {
            case 2:
                if (EnumStruct.FileInfo.Level2->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.FileInfo.Level2->Buffer;
                    *entriesread = EnumStruct.FileInfo.Level2->EntriesRead;
                }
                break;

            case 3:
                if (EnumStruct.FileInfo.Level3->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.FileInfo.Level3->Buffer;
                    *entriesread = EnumStruct.FileInfo.Level3->EntriesRead;
                }
                break;
        }
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetFileGetInfo(
    _In_ LMSTR servername,
    _In_ DWORD fileid,
    _In_ DWORD level,
    _Out_ LPBYTE *bufptr)
{
    NET_API_STATUS status = 0;

    TRACE("NetFileGetInfo(%s %lu %lu %p)\n",
          debugstr_w(servername), fileid, level, bufptr);

    *bufptr = NULL;

    RpcTryExcept
    {
        status = NetrFileGetInfo(servername,
                                 fileid,
                                 level,
                                 (LPFILE_INFO)bufptr);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetRemoteTOD(
    _In_ LPCWSTR UncServerName,
    _Out_ LPBYTE *BufferPtr)
{
    NET_API_STATUS status = 0;

    TRACE("NetRemoteTOD(%s %p)\n",
          debugstr_w(UncServerName), BufferPtr);

    *BufferPtr = NULL;

    RpcTryExcept
    {
        status = NetrRemoteTOD((SRVSVC_HANDLE)UncServerName,
                               (LPTIME_OF_DAY_INFO *)BufferPtr);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetServerDiskEnum(
    _In_ LMSTR servername,
    _In_ DWORD level,
    _Out_ LPBYTE *bufptr,
    _In_ DWORD prefmaxlen,
    _Out_ LPDWORD entriesread,
    _Out_ LPDWORD totalentries,
    _Inout_ LPDWORD resume_handle)
{
    DISK_ENUM_CONTAINER EnumContainer;
    NET_API_STATUS status = 0;

    TRACE("NetServerDiskEnum(%s %lu %p %lu %p %p %p)\n",
          debugstr_w(servername), level, bufptr, prefmaxlen,
          entriesread, totalentries, resume_handle);

    EnumContainer.EntriesRead = 0;
    EnumContainer.Buffer = NULL;

    RpcTryExcept
    {
        status = NetrServerDiskEnum(servername,
                                    level,
                                    &EnumContainer,
                                    prefmaxlen,
                                    totalentries,
                                    resume_handle);

        if (EnumContainer.Buffer != NULL)
        {
            *bufptr = (LPBYTE)EnumContainer.Buffer;
        }
        else
        {
            *bufptr = NULL;
        }

        if (EnumContainer.EntriesRead > 0)
        {
            *entriesread = EnumContainer.EntriesRead - 1;
        }
        else
        {
            *entriesread = 0;
        }
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetServerGetInfo(
    LMSTR servername,
    DWORD level,
    LPBYTE *bufptr)
{
    NET_API_STATUS status = 0;

    TRACE("NetServerGetInfo(%s %lu %p)\n",
          debugstr_w(servername), level, bufptr);

    *bufptr = NULL;

    RpcTryExcept
    {
        status = NetrServerGetInfo(servername,
                                   level,
                                   (LPSERVER_INFO *)bufptr);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetServerSetInfo(
    _In_ LPWSTR servername,
    _In_ DWORD level,
    _In_ LPBYTE buf,
    _Out_ LPDWORD parm_err)
{
    NET_API_STATUS status = 0;

    TRACE("NetServerSetInfo(%s %lu %p %p)\n",
          debugstr_w(servername), level, buf, parm_err);

    RpcTryExcept
    {
        status = NetrServerSetInfo(servername,
                                   level,
                                   (LPSERVER_INFO)&buf,
                                   parm_err);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
I_NetServerSetServiceBits(
    _In_ LPWSTR servername,
    _In_ LPWSTR transport,
    _In_ DWORD servicebits,
    _In_ DWORD updateimmediately)
{
    NET_API_STATUS status = 0;

    TRACE("I_NetServerSetServiceBits(%s %s 0x%lx %lu)\n",
          debugstr_w(servername), debugstr_w(transport), servicebits, updateimmediately);

    RpcTryExcept
    {
        status = NetrServerSetServiceBits(servername,
                                          transport,
                                          servicebits,
                                          updateimmediately);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetServerTransportAdd(
    _In_ LPWSTR servername,
    _In_ DWORD level,
    _In_ LPBYTE bufptr)
{
    NET_API_STATUS status = 0;

    TRACE("NetServerTransportAdd(%s %lu %p)\n",
          debugstr_w(servername), level, bufptr);

    RpcTryExcept
    {
        status = NetrServerTransportAdd(servername,
                                        level,
                                        (LPSERVER_TRANSPORT_INFO_0)bufptr);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetServerTransportAddEx(
    _In_ LPWSTR servername,
    _In_ DWORD level,
    _In_ LPBYTE bufptr)
{
    NET_API_STATUS status = 0;

    TRACE("NetServerTransportAddEx(%s %lu %p)\n",
          debugstr_w(servername), level, bufptr);

    RpcTryExcept
    {
        status = NetrServerTransportAddEx(servername,
                                          level,
                                          (LPTRANSPORT_INFO)bufptr);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetServerTransportDel(
    _In_ LPWSTR servername,
    _In_ DWORD level,
    _In_ LPBYTE bufptr)
{
    NET_API_STATUS status = 0;

    TRACE("NetServerTransportDel(%s %lu %p)\n",
          debugstr_w(servername), level, bufptr);

    RpcTryExcept
    {
        status = NetrServerTransportDel(servername,
                                        level,
                                        (LPSERVER_TRANSPORT_INFO_0)bufptr);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetServerTransportEnum(
    _In_ LPWSTR servername,
    _In_ DWORD level,
    _Out_ LPBYTE *bufptr,
    _In_ DWORD prefmaxlen,
    _Out_ LPDWORD entriesread,
    _Out_ LPDWORD totalentries,
    _Inout_ LPDWORD resume_handle)
{
    SERVER_XPORT_ENUM_STRUCT EnumStruct;
    SERVER_XPORT_INFO_0_CONTAINER Level0Container = {0, NULL};
    SERVER_XPORT_INFO_1_CONTAINER Level1Container = {0, NULL};
    NET_API_STATUS status = 0;

    TRACE("NetServerTransportEnum(%s %lu %p %lu %p %p %p)\n",
          debugstr_w(servername), level, bufptr, prefmaxlen,
          entriesread, totalentries, resume_handle);

    EnumStruct.Level = level;
    switch (level)
    {
        case 0:
            EnumStruct.XportInfo.Level0 = &Level0Container;
            break;

        case 1:
            EnumStruct.XportInfo.Level1 = &Level1Container;
            break;
    }

    RpcTryExcept
    {
        status = NetrServerTransportEnum(servername,
                                         &EnumStruct,
                                         prefmaxlen,
                                         totalentries,
                                         resume_handle);

        switch (level)
        {
            case 0:
                if (EnumStruct.XportInfo.Level0->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.XportInfo.Level0->Buffer;
                    *entriesread = EnumStruct.XportInfo.Level0->EntriesRead;
                }
                break;

            case 1:
                if (EnumStruct.XportInfo.Level1->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.XportInfo.Level1->Buffer;
                    *entriesread = EnumStruct.XportInfo.Level1->EntriesRead;
                }
                break;
        }
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetSessionDel(
    _In_opt_ LMSTR servername,
    _In_opt_ LMSTR UncClientName,
    _In_opt_ LMSTR username)
{
    NET_API_STATUS status = 0;

    TRACE("NetSessionDel(%s %s %s)\n",
          debugstr_w(servername), debugstr_w(UncClientName), debugstr_w(username));

    RpcTryExcept
    {
        status = NetrSessionDel(servername,
                                UncClientName,
                                username);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetSessionEnum(
    _In_opt_ LMSTR servername,
    _In_opt_ LMSTR UncClientName,
    _In_opt_ LMSTR username,
    _In_ DWORD level,
    _Out_ LPBYTE *bufptr,
    _In_ DWORD prefmaxlen,
    _Out_ LPDWORD entriesread,
    _Out_ LPDWORD totalentries,
    _Inout_ LPDWORD resume_handle)
{
    SESSION_ENUM_STRUCT EnumStruct;
    SESSION_INFO_0_CONTAINER Level0Container = {0, NULL};
    SESSION_INFO_1_CONTAINER Level1Container = {0, NULL};
    SESSION_INFO_2_CONTAINER Level2Container = {0, NULL};
    SESSION_INFO_10_CONTAINER Level10Container = {0, NULL};
    SESSION_INFO_502_CONTAINER Level502Container = {0, NULL};
    NET_API_STATUS status = 0;

    TRACE("NetSessionEnum(%s %s %s %lu %p %lu %p %p %p)\n",
          debugstr_w(servername), debugstr_w(UncClientName), debugstr_w(username),
          level, bufptr, prefmaxlen, entriesread, totalentries, resume_handle);

    if (level > 2 && level != 10 && level != 502)
        return ERROR_INVALID_LEVEL;

    *bufptr = NULL;
    *entriesread = 0;

    EnumStruct.Level = level;
    switch (level)
    {
        case 0:
            EnumStruct.SessionInfo.Level0 = &Level0Container;
            break;

        case 1:
            EnumStruct.SessionInfo.Level1 = &Level1Container;
            break;

        case 2:
            EnumStruct.SessionInfo.Level2 = &Level2Container;
            break;

        case 10:
            EnumStruct.SessionInfo.Level10 = &Level10Container;
            break;

        case 502:
            EnumStruct.SessionInfo.Level502 = &Level502Container;
            break;
    }

    RpcTryExcept
    {
        status = NetrSessionEnum(servername,
                                 UncClientName,
                                 username,
                                 &EnumStruct,
                                 prefmaxlen,
                                 totalentries,
                                 resume_handle);

        switch (level)
        {
            case 0:
                if (EnumStruct.SessionInfo.Level0->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.SessionInfo.Level0->Buffer;
                    *entriesread = EnumStruct.SessionInfo.Level0->EntriesRead;
                }
                break;

            case 1:
                if (EnumStruct.SessionInfo.Level1->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.SessionInfo.Level1->Buffer;
                    *entriesread = EnumStruct.SessionInfo.Level1->EntriesRead;
                }
                break;

            case 2:
                if (EnumStruct.SessionInfo.Level2->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.SessionInfo.Level2->Buffer;
                    *entriesread = EnumStruct.SessionInfo.Level2->EntriesRead;
                }
                break;

            case 10:
                if (EnumStruct.SessionInfo.Level10->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.SessionInfo.Level10->Buffer;
                    *entriesread = EnumStruct.SessionInfo.Level10->EntriesRead;
                }
                break;

            case 502:
                if (EnumStruct.SessionInfo.Level502->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.SessionInfo.Level502->Buffer;
                    *entriesread = EnumStruct.SessionInfo.Level502->EntriesRead;
                }
                break;
        }
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetSessionGetInfo(
    _In_opt_ LMSTR servername,
    _In_ LMSTR UncClientName,
    _In_ LMSTR username,
    _In_ DWORD level,
    _Out_ LPBYTE *bufptr)
{
    SESSION_ENUM_STRUCT EnumStruct;
    SESSION_INFO_0_CONTAINER Level0Container = {0, NULL};
    SESSION_INFO_1_CONTAINER Level1Container = {0, NULL};
    SESSION_INFO_2_CONTAINER Level2Container = {0, NULL};
    SESSION_INFO_10_CONTAINER Level10Container = {0, NULL};
    DWORD dwTotalEntries;
    NET_API_STATUS status = 0;

    TRACE("NetSessionGetInfo(%s %s %s %lu %p)\n",
          debugstr_w(servername), debugstr_w(UncClientName),
          debugstr_w(username), level, bufptr);

    if (level > 2 && level != 10)
        return ERROR_INVALID_LEVEL;

    if (UncClientName == NULL || username == NULL)
        return ERROR_INVALID_PARAMETER;

    *bufptr = NULL;

    EnumStruct.Level = level;
    switch (level)
    {
        case 0:
            EnumStruct.SessionInfo.Level0 = &Level0Container;
            break;

        case 1:
            EnumStruct.SessionInfo.Level1 = &Level1Container;
            break;

        case 2:
            EnumStruct.SessionInfo.Level2 = &Level2Container;
            break;

        case 10:
            EnumStruct.SessionInfo.Level10 = &Level10Container;
            break;
    }

    RpcTryExcept
    {
        status = NetrSessionEnum(servername,
                                 UncClientName,
                                 username,
                                 &EnumStruct,
                                 MAX_PREFERRED_LENGTH, //(DWORD)-1,
                                 &dwTotalEntries,
                                 NULL);

        switch (level)
        {
            case 0:
                if (EnumStruct.SessionInfo.Level0->Buffer != NULL)
                    *bufptr = (LPBYTE)EnumStruct.SessionInfo.Level0->Buffer;
                break;

            case 1:
                if (EnumStruct.SessionInfo.Level1->Buffer != NULL)
                    *bufptr = (LPBYTE)EnumStruct.SessionInfo.Level1->Buffer;
                break;

            case 2:
                if (EnumStruct.SessionInfo.Level2->Buffer != NULL)
                    *bufptr = (LPBYTE)EnumStruct.SessionInfo.Level2->Buffer;
                break;

            case 10:
                if (EnumStruct.SessionInfo.Level10->Buffer != NULL)
                    *bufptr = (LPBYTE)EnumStruct.SessionInfo.Level10->Buffer;
                break;
        }
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetShareAdd(
    _In_ LMSTR servername,
    _In_ DWORD level,
    _In_ LPBYTE buf,
    _Out_ LPDWORD parm_err)
{
    NET_API_STATUS status = 0;

    TRACE("NetShareAdd(%s %lu %p %p)\n",
          debugstr_w(servername), level, buf, parm_err);

    if (level != 2 && level != 502 && level != 503)
        return ERROR_INVALID_LEVEL;

    RpcTryExcept
    {
        status = NetrShareAdd(servername,
                              level,
                              (LPSHARE_INFO)&buf,
                              parm_err);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetShareCheck(
    _In_ LMSTR servername,
    _In_ LMSTR device,
    _Out_ LPDWORD type)
{
    NET_API_STATUS status = 0;

    TRACE("NetShareCheck(%s %s %p)\n",
          debugstr_w(servername), debugstr_w(device), type);

    RpcTryExcept
    {
        status = NetrShareCheck(servername,
                                device,
                                type);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetShareDel(
    _In_ LMSTR servername,
    _In_ LMSTR netname,
    _In_ DWORD reserved)
{
    NET_API_STATUS status = 0;

    TRACE("NetShareDel(%s %s %lu)\n",
          debugstr_w(servername), debugstr_w(netname), reserved);

    if (netname == NULL || (*netname == 0) || reserved != 0)
        return ERROR_INVALID_PARAMETER;

    RpcTryExcept
    {
        status = NetrShareDel(servername,
                              netname,
                              reserved);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetShareDelSticky(
    _In_ LMSTR servername,
    _In_ LMSTR netname,
    _In_ DWORD reserved)
{
    NET_API_STATUS status = 0;

    TRACE("NetShareDelSticky(%s %s %lu)\n",
          debugstr_w(servername), debugstr_w(netname), reserved);

    if (netname == NULL || (*netname == 0) || reserved != 0)
        return ERROR_INVALID_PARAMETER;

    RpcTryExcept
    {
        status = NetrShareDelSticky(servername,
                                    netname,
                                    reserved);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}

/* the local computer's name, with or without its leading backslashes: its shares are the
 * local srvsvc's, not a server the engine reaches */
static BOOL
NetShareEnumIsLocal(LMSTR servername)
{
    WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD Size = ARRAYSIZE(Computer);

    if (servername[0] == L'\\' && servername[1] == L'\\')
        servername += 2;
    return GetComputerNameW(Computer, &Size) && _wcsicmp(servername, Computer) == 0;
}

/* "Disk", "Print", "Comm", "IPC" (the engine's words for SRVSVC's types) as the share type */
static DWORD
NetShareEnumType(const WCHAR *Text)
{
    if (wcscmp(Text, L"Print") == 0)
        return STYPE_PRINTQ;
    if (wcscmp(Text, L"Comm") == 0)
        return STYPE_DEVICE;
    if (wcscmp(Text, L"IPC") == 0)
        return STYPE_IPC;
    if (wcscmp(Text, L"Disk") == 0)
        return STYPE_DISKTREE;
    return STYPE_SPECIAL;
}

/* the next non-empty line of the engine's reply, copied without its newline into Line (Chars
 * WCHARs; a longer line is cut); *Cursor moves past it. FALSE at the end. The reply is left as
 * it is, so the lines can be walked twice: counted, then built */
static BOOL
NetShareEnumNextLine(PCWSTR *Cursor, PWSTR Line, ULONG Chars)
{
    PCWSTR Start = *Cursor, End;
    ULONG Length;

    if (Start == NULL || Start[0] == 0)
    {
        *Cursor = NULL;
        return FALSE;
    }
    End = wcschr(Start, L'\n');
    Length = End != NULL ? (ULONG)(End - Start) : (ULONG)wcslen(Start);
    *Cursor = End != NULL ? End + 1 : Start + Length;
    while (Length > 0 && Start[0] == L'\r')
    {
        Start++;
        Length--;
    }
    if (Length == 0)
        return NetShareEnumNextLine(Cursor, Line, Chars);
    if (Length >= Chars)
        Length = Chars - 1;
    CopyMemory(Line, Start, Length * sizeof(WCHAR));
    Line[Length] = 0;
    return TRUE;
}

/* one line's three fields, NUL-terminated in place (a missing field is empty) */
static VOID
NetShareEnumFields(PWSTR Line, PWSTR Fields[3])
{
    INT f;

    for (f = 0; f < 3; f++)
    {
        PWSTR Tab = wcschr(Line, L'\t');

        Fields[f] = Line;
        if (Tab == NULL)
        {
            Line += wcslen(Line);
            continue;
        }
        *Tab = 0;
        Line = Tab + 1;
    }
}

/* The SMB client engine lists a remote server's shares where the srvsvc pipe cannot be reached
 * through the redirector yet: the control channel's SHARES command (SmbcCtlExecute, as the
 * provider sends the mapping commands) has the engine enumerate them - srvsvc through the
 * engine, on IPC$, with the account the caller's logon session opened the server's shares with
 * (netapi32 never sees it) - and answers a "<status>" line and "share<TAB>type<TAB>remark"
 * lines. The lines become SHARE_INFO_0 (level 0) or SHARE_INFO_1 (level 1) records in one
 * NetApiBuffer, the records first and their strings after, as the RPC returns them; prefmaxlen
 * other than MAX_PREFERRED_LENGTH keeps the records that fit (ERROR_MORE_DATA). NO_ERROR when
 * the engine listed the server (even to nothing); ERROR_ACCESS_DENIED when it refused the
 * account, ERROR_BAD_NET_PATH when it could not reach or list it; ERROR_GEN_FAILURE when the
 * engine did not answer (the caller takes the RPC then). */
static NET_API_STATUS
NetShareEnumFromEngine(LMSTR servername,
                       DWORD level,
                       LPBYTE *bufptr,
                       DWORD prefmaxlen,
                       LPDWORD entriesread,
                       LPDWORD totalentries)
{
    WCHAR Request[SMBC_CTL_PAYLOAD_CHARS], Reply[SMBC_CTL_PAYLOAD_CHARS];
    ULONG ReplyChars = 0;
    PCWSTR Cursor, Lines;
    PWSTR End, Strings;
    WCHAR Line[SMBC_CTL_PAYLOAD_CHARS];
    BOOL Cut;
    LPBYTE Buffer;
    DWORD Error, Count = 0, Fitted = 0, RecordSize, Bytes = 0, StringsUsed = 0;
    INT Length;

    Length = _snwprintf(Request, ARRAYSIZE(Request) - 1, L"SHARES|%s", servername);
    Request[ARRAYSIZE(Request) - 1] = 0;
    if (Length < 0 || Length >= ARRAYSIZE(Request) - 1)
        return ERROR_GEN_FAILURE;
    Error = SmbcCtlExecute(Request, Reply, ARRAYSIZE(Reply), &ReplyChars);
    if (Error != ERROR_SUCCESS)
    {
        TRACE("NetShareEnum: the control channel answered %lu\n", Error);
        return ERROR_GEN_FAILURE;
    }
    Reply[ARRAYSIZE(Reply) - 1] = 0;

    /* the first line is the engine's verdict: a status code and nothing else */
    Cursor = Reply;
    if (!NetShareEnumNextLine(&Cursor, Line, ARRAYSIZE(Line)))
        return ERROR_GEN_FAILURE;
    Error = (DWORD)wcstoul(Line, &End, 10);
    if (End == Line || *End != 0)
        return ERROR_GEN_FAILURE;
    Cut = Error == ERROR_MORE_DATA;
    if (Error != ERROR_SUCCESS && !Cut)
        return Error;
    Lines = Cursor;      /* the shares' lines come after the verdict */
    RecordSize = level == 0 ? sizeof(SHARE_INFO_0) : sizeof(SHARE_INFO_1);
    for (Cursor = Lines; NetShareEnumNextLine(&Cursor, Line, ARRAYSIZE(Line)); )
    {
        Count++;
        Bytes += RecordSize + (DWORD)((wcslen(Line) + 2) * sizeof(WCHAR));
    }
    *bufptr = NULL;
    *entriesread = 0;
    *totalentries = Count;
    if (Count == 0)
        return Error;         /* listed to nothing (MORE_DATA here: the lines did not fit at all) */
    Error = NetApiBufferAllocate(Bytes, (PVOID *)&Buffer);
    if (Error != NERR_Success)
        return Error;
    ZeroMemory(Buffer, Bytes);
    Strings = (PWSTR)(Buffer + Count * RecordSize);
    for (Cursor = Lines; NetShareEnumNextLine(&Cursor, Line, ARRAYSIZE(Line)); )
    {
        PWSTR Fields[3];
        DWORD NameBytes, RemarkBytes;

        NetShareEnumFields(Line, Fields);
        NameBytes = (DWORD)((wcslen(Fields[0]) + 1) * sizeof(WCHAR));
        RemarkBytes = level != 0 && Fields[2][0] != 0 ? (DWORD)((wcslen(Fields[2]) + 1) * sizeof(WCHAR)) : 0;
        if (prefmaxlen != MAX_PREFERRED_LENGTH &&
            (Fitted + 1) * RecordSize + StringsUsed + NameBytes + RemarkBytes > prefmaxlen)
        {
            break;   /* the records that fit; the return says 234 */
        }
        if (level == 0)
            ((PSHARE_INFO_0)Buffer)[Fitted].shi0_netname = Strings;
        else
        {
            ((PSHARE_INFO_1)Buffer)[Fitted].shi1_netname = Strings;
            ((PSHARE_INFO_1)Buffer)[Fitted].shi1_type = NetShareEnumType(Fields[1]);
        }
        CopyMemory(Strings, Fields[0], NameBytes);
        Strings = (PWSTR)((LPBYTE)Strings + NameBytes);
        if (RemarkBytes != 0)
        {
            ((PSHARE_INFO_1)Buffer)[Fitted].shi1_remark = Strings;
            CopyMemory(Strings, Fields[2], RemarkBytes);
            Strings = (PWSTR)((LPBYTE)Strings + RemarkBytes);
        }
        StringsUsed += NameBytes + RemarkBytes;
        Fitted++;
    }
    *bufptr = Buffer;
    *entriesread = Fitted;
    return Fitted == Count && !Cut ? ERROR_SUCCESS : ERROR_MORE_DATA;
}

NET_API_STATUS
WINAPI
NetShareEnum(
    _In_ LMSTR servername,
    _In_ DWORD level,
    _Out_ LPBYTE *bufptr,
    _In_ DWORD prefmaxlen,
    _Out_ LPDWORD entriesread,
    _Out_ LPDWORD totalentries,
    _Inout_ LPDWORD resume_handle)
{
    SHARE_ENUM_STRUCT EnumStruct;
    SHARE_INFO_0_CONTAINER Level0Container = {0, NULL};
    SHARE_INFO_1_CONTAINER Level1Container = {0, NULL};
    SHARE_INFO_2_CONTAINER Level2Container = {0, NULL};
    SHARE_INFO_502_CONTAINER Level502Container = {0, NULL};
    NET_API_STATUS status = 0;

    TRACE("NetShareEnum(%s %lu %p %lu %p %p %p)\n",
          debugstr_w(servername), level, bufptr, prefmaxlen,
          entriesread, totalentries, resume_handle);

    if (level > 2 && level != 502)
        return ERROR_INVALID_LEVEL;

    *bufptr = NULL;
    *entriesread = 0;
    *totalentries = 0;

    if (servername != NULL && level <= 1 && !NetShareEnumIsLocal(servername))
    {
        /* the engine lists a remote server where the srvsvc pipe cannot be reached; the RPC
         * only when the engine did not answer */
        status = NetShareEnumFromEngine(servername, level, bufptr, prefmaxlen, entriesread, totalentries);
        if (status != ERROR_GEN_FAILURE)
            return status;
    }

    EnumStruct.Level = level;
    switch (level)
    {
        case 0:
            EnumStruct.ShareInfo.Level0 = &Level0Container;
            break;

        case 1:
            EnumStruct.ShareInfo.Level1 = &Level1Container;
            break;

        case 2:
            EnumStruct.ShareInfo.Level2 = &Level2Container;
            break;

        case 502:
            EnumStruct.ShareInfo.Level502 = &Level502Container;
            break;
    }

    RpcTryExcept
    {
        status = NetrShareEnum(servername,
                               &EnumStruct,
                               prefmaxlen,
                               totalentries,
                               resume_handle);

        switch (level)
        {
            case 0:
                if (EnumStruct.ShareInfo.Level0->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.ShareInfo.Level0->Buffer;
                    *entriesread = EnumStruct.ShareInfo.Level0->EntriesRead;
                }
                break;

            case 1:
                if (EnumStruct.ShareInfo.Level1->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.ShareInfo.Level1->Buffer;
                    *entriesread = EnumStruct.ShareInfo.Level1->EntriesRead;
                }
                break;

            case 2:
                if (EnumStruct.ShareInfo.Level2->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.ShareInfo.Level2->Buffer;
                    *entriesread = EnumStruct.ShareInfo.Level2->EntriesRead;
                }
                break;

            case 502:
                if (EnumStruct.ShareInfo.Level502->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.ShareInfo.Level502->Buffer;
                    *entriesread = EnumStruct.ShareInfo.Level502->EntriesRead;
                }
                break;
        }
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetShareEnumSticky(
    _In_ LMSTR servername,
    _In_ DWORD level,
    _Out_ LPBYTE *bufptr,
    _In_ DWORD prefmaxlen,
    _Out_ LPDWORD entriesread,
    _Out_ LPDWORD totalentries,
    _Inout_ LPDWORD resume_handle)
{
    SHARE_ENUM_STRUCT EnumStruct;
    SHARE_INFO_0_CONTAINER Level0Container = {0, NULL};
    SHARE_INFO_1_CONTAINER Level1Container = {0, NULL};
    SHARE_INFO_2_CONTAINER Level2Container = {0, NULL};
    SHARE_INFO_502_CONTAINER Level502Container = {0, NULL};
    NET_API_STATUS status = 0;

    TRACE("NetShareEnumSticky(%s %lu %p %lu %p %p %p)\n",
          debugstr_w(servername), level, bufptr, prefmaxlen,
          entriesread, totalentries, resume_handle);

    if (level > 2 && level != 502)
        return ERROR_INVALID_LEVEL;

    *bufptr = NULL;
    *entriesread = 0;
    *totalentries = 0;

    EnumStruct.Level = level;
    switch (level)
    {
        case 0:
            EnumStruct.ShareInfo.Level0 = &Level0Container;
            break;

        case 1:
            EnumStruct.ShareInfo.Level1 = &Level1Container;
            break;

        case 2:
            EnumStruct.ShareInfo.Level2 = &Level2Container;
            break;

        case 502:
            EnumStruct.ShareInfo.Level502 = &Level502Container;
            break;
    }

    RpcTryExcept
    {
        status = NetrShareEnum(servername,
                               (LPSHARE_ENUM_STRUCT)&EnumStruct,
                               prefmaxlen,
                               totalentries,
                               resume_handle);

        switch (level)
        {
            case 0:
                if (EnumStruct.ShareInfo.Level0->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.ShareInfo.Level0->Buffer;
                    *entriesread = EnumStruct.ShareInfo.Level0->EntriesRead;
                }
                break;

            case 1:
                if (EnumStruct.ShareInfo.Level1->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.ShareInfo.Level1->Buffer;
                    *entriesread = EnumStruct.ShareInfo.Level1->EntriesRead;
                }
                break;

            case 2:
                if (EnumStruct.ShareInfo.Level2->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.ShareInfo.Level2->Buffer;
                    *entriesread = EnumStruct.ShareInfo.Level2->EntriesRead;
                }
                break;

            case 502:
                if (EnumStruct.ShareInfo.Level502->Buffer != NULL)
                {
                    *bufptr = (LPBYTE)EnumStruct.ShareInfo.Level502->Buffer;
                    *entriesread = EnumStruct.ShareInfo.Level502->EntriesRead;
                }
                break;
        }
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetShareGetInfo(
    _In_ LMSTR servername,
    _In_ LMSTR netname,
    _In_ DWORD level,
    _Out_ LPBYTE *bufptr)
{
    NET_API_STATUS status = 0;

    TRACE("NetShareGetInfo(%s %s %lu %p)\n",
          debugstr_w(servername), debugstr_w(netname), level, bufptr);

    if (level > 2 && level != 502 && level != 1005)
        return ERROR_INVALID_LEVEL;

    if (netname == NULL || *netname == 0)
        return ERROR_INVALID_PARAMETER;

    *bufptr = NULL;

    RpcTryExcept
    {
        status = NetrShareGetInfo(servername,
                                  netname,
                                  level,
                                  (LPSHARE_INFO)bufptr);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}


NET_API_STATUS
WINAPI
NetShareSetInfo(
    _In_  LPWSTR servername,
    _In_  LPWSTR netname,
    _In_  DWORD level,
    _In_  LPBYTE buf,
    _Out_ LPDWORD parm_err)
{
    NET_API_STATUS status = 0;

    TRACE("NetShareSetInfo(%s %s %lu %p %p)\n",
          debugstr_w(servername), debugstr_w(netname), level, buf, parm_err);

    if (level != 2 && level != 502 && level != 503 && level != 1004 &&
        level != 1005 && level != 1006 && level != 1501)
        return ERROR_INVALID_LEVEL;

    RpcTryExcept
    {
        status = NetrShareSetInfo(servername,
                                  netname,
                                  level,
                                  (LPSHARE_INFO)&buf,
                                  parm_err);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status = RpcExceptionCode();
    }
    RpcEndExcept;

    return status;
}

/* EOF */
