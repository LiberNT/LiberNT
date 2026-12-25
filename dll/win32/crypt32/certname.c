/*
 * PROJECT:     LiberNT crypt32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Search attributes in certificate names
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <wincrypt.h>
#include <string.h>
#include <wchar.h>

static BOOL
CertMatchesAttribute(DWORD Flags, const CERT_RDN_ATTR *Stored, const CERT_RDN_ATTR *Wanted)
{
    const DWORD Size = Wanted->Value.cbData;

    if (Wanted->pszObjId && strcmp(Stored->pszObjId, Wanted->pszObjId))
        return FALSE;
    if (Wanted->dwValueType != CERT_RDN_ANY_TYPE && Wanted->dwValueType != Stored->dwValueType)
        return FALSE;
    if (!Wanted->Value.pbData)
        return TRUE;
    if (Stored->Value.cbData != Size)
        return FALSE;
    if (!(Flags & CERT_CASE_INSENSITIVE_IS_RDN_ATTRS_FLAG))
        return !memcmp(Stored->Value.pbData, Wanted->Value.pbData, Size);
    if (Flags & CERT_UNICODE_IS_RDN_ATTRS_FLAG)
    {
        return CompareStringOrdinal((const WCHAR *)Stored->Value.pbData, Size / sizeof(WCHAR),
                                    (const WCHAR *)Wanted->Value.pbData, Size / sizeof(WCHAR), TRUE) == CSTR_EQUAL;
    }
    return !_memicmp(Stored->Value.pbData, Wanted->Value.pbData, Size);
}

static BOOL
CertNameHasAttribute(DWORD Flags, const CERT_NAME_INFO *Name, const CERT_RDN_ATTR *Wanted)
{
    DWORD Element, Index;

    for (Element = 0; Element < Name->cRDN; Element++)
    {
        for (Index = 0; Index < Name->rgRDN[Element].cRDNAttr; Index++)
        {
            if (CertMatchesAttribute(Flags, &Name->rgRDN[Element].rgRDNAttr[Index], Wanted))
                return TRUE;
        }
    }
    return FALSE;
}

BOOL WINAPI
CertIsRDNAttrsInCertificateName(DWORD Encoding, DWORD Flags, PCERT_NAME_BLOB CertificateName, PCERT_RDN Attributes)
{
    const char *Type = (Flags & CERT_UNICODE_IS_RDN_ATTRS_FLAG) ? X509_UNICODE_NAME : X509_NAME;
    CERT_NAME_INFO *Name;
    DWORD Index, Size;
    BOOL Found = TRUE;

    if (!CryptDecodeObjectEx(Encoding, Type, CertificateName->pbData, CertificateName->cbData,
                             CRYPT_DECODE_ALLOC_FLAG, NULL, &Name, &Size))
        return FALSE;
    for (Index = 0; Found && Index < Attributes->cRDNAttr; Index++)
        Found = CertNameHasAttribute(Flags, Name, &Attributes->rgRDNAttr[Index]);
    LocalFree(Name);
    if (!Found)
        SetLastError(CRYPT_E_NO_MATCH);
    return Found;
}
