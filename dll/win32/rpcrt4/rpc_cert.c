/*
 * PROJECT:     LiberNT RPC runtime
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Principal names generated from certificates
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "windef.h"
#include "winbase.h"
#include "winerror.h"
#include "wincrypt.h"
#include "rpc.h"
#include "rpcssl.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(rpc);

static const WCHAR FullPrefix[] = L"fullsic:";
static const WCHAR StandardPrefix[] = L"msstd:";

static DWORD
AppendName(PWSTR Buffer, DWORD Offset, PCERT_NAME_BLOB Name)
{
    DWORD Length = CertNameToStrW(X509_ASN_ENCODING, Name, CERT_X500_NAME_STR, NULL, 0);

    if (Length == 0)
        return Offset;
    Length--;
    if (Buffer)
    {
        Buffer[Offset] = L'\\';
        Buffer[Offset + 1] = L'<';
        CertNameToStrW(X509_ASN_ENCODING, Name, CERT_X500_NAME_STR, Buffer + Offset + 2, Length + 1);
        Buffer[Offset + 2 + Length] = L'>';
    }
    return Offset + 3 + Length;
}

static RPC_STATUS
BuildFullName(PCCERT_CONTEXT Context, PWSTR *Result)
{
    PCCERT_CHAIN_CONTEXT Chain = NULL;
    CERT_CHAIN_PARA Parameters;
    PCERT_SIMPLE_CHAIN Simple = NULL;
    DWORD Index, Length, Pass;
    PWSTR Buffer = NULL;

    memset(&Parameters, 0, sizeof(Parameters));
    Parameters.cbSize = sizeof(Parameters);
    if (CertGetCertificateChain(NULL, Context, NULL, NULL, &Parameters, 0, NULL, &Chain) &&
        Chain->cChain > 0 && Chain->rgpChain[0]->cElement > 0)
    {
        Simple = Chain->rgpChain[0];
    }

    for (Pass = 0; Pass < 2; Pass++)
    {
        Length = ARRAY_SIZE(FullPrefix) - 1;
        if (Buffer)
            memcpy(Buffer, FullPrefix, Length * sizeof(WCHAR));
        if (Simple)
        {
            for (Index = Simple->cElement; Index > 0; Index--)
                Length = AppendName(Buffer, Length, &Simple->rgpElement[Index - 1]->pCertContext->pCertInfo->Subject);
        }
        else
        {
            Length = AppendName(Buffer, Length, &Context->pCertInfo->Subject);
        }
        if (Buffer)
        {
            Buffer[Length] = 0;
            break;
        }
        Buffer = malloc((Length + 1) * sizeof(WCHAR));
        if (!Buffer)
            break;
    }

    if (Chain)
        CertFreeCertificateChain(Chain);
    if (!Buffer)
        return RPC_S_OUT_OF_MEMORY;
    *Result = Buffer;
    return RPC_S_OK;
}

static RPC_STATUS
BuildStandardName(PCCERT_CONTEXT Context, PWSTR *Result)
{
    static const DWORD Types[] = { CERT_NAME_EMAIL_TYPE, CERT_NAME_ATTR_TYPE, CERT_NAME_SIMPLE_DISPLAY_TYPE };
    DWORD Index, Length = 1, Prefix = ARRAY_SIZE(StandardPrefix) - 1;
    PWSTR Buffer;

    for (Index = 0; Index < ARRAY_SIZE(Types); Index++)
    {
        Length = CertGetNameStringW(Context, Types[Index], 0,
                                    Types[Index] == CERT_NAME_ATTR_TYPE ? (void *)szOID_COMMON_NAME : NULL, NULL, 0);
        if (Length > 1)
            break;
    }
    if (Index == ARRAY_SIZE(Types))
        Length = 1;

    Buffer = malloc((Prefix + Length) * sizeof(WCHAR));
    if (!Buffer)
        return RPC_S_OUT_OF_MEMORY;
    memcpy(Buffer, StandardPrefix, Prefix * sizeof(WCHAR));
    Buffer[Prefix] = 0;
    if (Index < ARRAY_SIZE(Types))
        CertGetNameStringW(Context, Types[Index], 0,
                           Types[Index] == CERT_NAME_ATTR_TYPE ? (void *)szOID_COMMON_NAME : NULL, Buffer + Prefix, Length);
    *Result = Buffer;
    return RPC_S_OK;
}

RPC_STATUS
RPC_ENTRY
RpcCertGeneratePrincipalNameW(PCCERT_CONTEXT Context, DWORD Flags, RPC_WSTR *pBuffer)
{
    PWSTR Result = NULL;
    RPC_STATUS Status;

    TRACE("%p %#lx %p\n", Context, Flags, pBuffer);

    if (!Context || !Context->pCertInfo || !pBuffer)
        return RPC_S_INVALID_ARG;
    if (Flags & RPC_C_FULL_CERT_CHAIN)
        Status = BuildFullName(Context, &Result);
    else
        Status = BuildStandardName(Context, &Result);
    if (Status == RPC_S_OK)
        *pBuffer = (RPC_WSTR)Result;
    return Status;
}

RPC_STATUS
RPC_ENTRY
RpcCertGeneratePrincipalNameA(PCCERT_CONTEXT Context, DWORD Flags, RPC_CSTR *pBuffer)
{
    RPC_WSTR Wide = NULL;
    RPC_STATUS Status;
    PSTR Narrow;
    int Length;

    TRACE("%p %#lx %p\n", Context, Flags, pBuffer);

    if (!pBuffer)
        return RPC_S_INVALID_ARG;
    Status = RpcCertGeneratePrincipalNameW(Context, Flags, &Wide);
    if (Status != RPC_S_OK)
        return Status;
    Length = WideCharToMultiByte(CP_ACP, 0, (PCWSTR)Wide, -1, NULL, 0, NULL, NULL);
    Narrow = Length > 0 ? malloc(Length) : NULL;
    if (!Narrow)
    {
        free(Wide);
        return RPC_S_OUT_OF_MEMORY;
    }
    WideCharToMultiByte(CP_ACP, 0, (PCWSTR)Wide, -1, Narrow, Length, NULL, NULL);
    free(Wide);
    *pBuffer = (RPC_CSTR)Narrow;
    return RPC_S_OK;
}
