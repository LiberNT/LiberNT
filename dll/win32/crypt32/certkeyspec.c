/*
 * PROJECT:     LiberNT crypt32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Key specification of a certificate
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wincrypt.h>
#include <string.h>
#include <wchar.h>
#include "crypt32_private.h"

static BOOL
CertReadKeyContext(PCCERT_CONTEXT Context, CERT_KEY_CONTEXT *KeyContext)
{
    DWORD Size = sizeof(*KeyContext);

    return CertGetCertificateContextProperty(Context, CERT_KEY_CONTEXT_PROP_ID, KeyContext, &Size);
}

static BOOL
CertReadProviderKeySpec(PCCERT_CONTEXT Context, DWORD *KeySpec)
{
    CRYPT_KEY_PROV_INFO *Info;
    DWORD Size = 0;
    BOOL Success;

    if (!CertGetCertificateContextProperty(Context, CERT_KEY_PROV_INFO_PROP_ID, NULL, &Size))
        return FALSE;
    Info = CryptMemAlloc(Size);
    if (!Info)
    {
        SetLastError(ERROR_OUTOFMEMORY);
        return FALSE;
    }
    Success = CertGetCertificateContextProperty(Context, CERT_KEY_PROV_INFO_PROP_ID, Info, &Size);
    if (Success)
        *KeySpec = Info->dwKeySpec;
    CryptMemFree(Info);
    return Success;
}

BOOL
CertGetKeySpec(PCCERT_CONTEXT Context, void *Data, DWORD *Size)
{
    CERT_KEY_CONTEXT KeyContext;
    DWORD KeySpec, Available = *Size;

    if (CertReadKeyContext(Context, &KeyContext))
        KeySpec = KeyContext.dwKeySpec;
    else if (!CertReadProviderKeySpec(Context, &KeySpec))
        return FALSE;
    *Size = sizeof(KeySpec);
    if (!Data)
        return TRUE;
    if (Available < sizeof(KeySpec))
    {
        SetLastError(ERROR_MORE_DATA);
        return FALSE;
    }
    memcpy(Data, &KeySpec, sizeof(KeySpec));
    return TRUE;
}

BOOL
CertSetKeySpec(PCCERT_CONTEXT Context, const DWORD *KeySpec)
{
    CERT_KEY_CONTEXT KeyContext;

    if (!CertReadKeyContext(Context, &KeyContext))
        KeyContext.hCryptProv = 0;
    KeyContext.cbSize = sizeof(KeyContext);
    KeyContext.dwKeySpec = KeySpec ? *KeySpec : 0;
    return CertSetCertificateContextProperty(Context, CERT_KEY_CONTEXT_PROP_ID, CERT_STORE_NO_CRYPT_RELEASE_FLAG,
                                             &KeyContext);
}
