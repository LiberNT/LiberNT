/*
 * PROJECT:     LiberNT SDK
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     RPC functions that take crypt32 types
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

RPCRTAPI
RPC_STATUS
RPC_ENTRY
RpcCertGeneratePrincipalNameW(
    _In_ PCCERT_CONTEXT Context,
    _In_ DWORD Flags,
    _Outptr_ RPC_WSTR *pBuffer);

RPCRTAPI
RPC_STATUS
RPC_ENTRY
RpcCertGeneratePrincipalNameA(
    _In_ PCCERT_CONTEXT Context,
    _In_ DWORD Flags,
    _Outptr_ RPC_CSTR *pBuffer);

#ifdef UNICODE
#define RpcCertGeneratePrincipalName RpcCertGeneratePrincipalNameW
#else
#define RpcCertGeneratePrincipalName RpcCertGeneratePrincipalNameA
#endif

#ifdef __cplusplus
}
#endif
