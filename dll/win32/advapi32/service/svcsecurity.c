/*
 * PROJECT:     LiberNT advapi32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read the security descriptor of a service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <advapi32.h>
WINE_DEFAULT_DEBUG_CHANNEL(advapi);

BOOL
WINAPI
QueryServiceObjectSecurity(
    _In_ SC_HANDLE Service,
    _In_ SECURITY_INFORMATION Information,
    _Out_writes_bytes_opt_(Size) PSECURITY_DESCRIPTOR Descriptor,
    _In_ DWORD Size,
    _Out_ LPDWORD Needed)
{
    BYTE Empty;
    DWORD Error;

    /* The RPC runtime refuses a NULL buffer even when nothing is to be written to it */
    if (Descriptor == NULL && Size == 0) Descriptor = (PSECURITY_DESCRIPTOR)&Empty;

    RpcTryExcept
    {
        Error = RQueryServiceObjectSecurity((SC_RPC_HANDLE)Service, Information,
                                            (LPBYTE)Descriptor, Size, Needed);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (Error == ERROR_SUCCESS) return TRUE;

    TRACE("Service %p, information 0x%lx: error %lu\n", Service, Information, Error);
    SetLastError(Error);
    return FALSE;
}
