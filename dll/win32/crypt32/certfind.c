/*
 * PROJECT:     LiberNT CryptoAPI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Certificate searches by property, attribute, key usage and hash text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wincrypt.h>
#include <assert.h>
#include "crypt32_private.h"

#define SHA1_SIZE 20
#define SHA256_SIZE 32

typedef struct _CERT_SEARCH
{
    DWORD Encoding;
    DWORD Flags;
    DWORD Type;
    const void *Parameter;
    CRYPT_HASH_BLOB Hash;
    BYTE HashBytes[SHA1_SIZE];
} CERT_SEARCH;

static BOOL
CertHasProperty(PCCERT_CONTEXT Context, DWORD Property)
{
    DWORD Size = 0;

    return CertGetCertificateContextProperty(Context, Property, NULL, &Size);
}

static BOOL
CertHasExtension(PCCERT_CONTEXT Context, const char *Identifier)
{
    return CertFindExtension(Identifier, Context->pCertInfo->cExtension, Context->pCertInfo->rgExtension) != NULL;
}

static BOOL
CertMatchesHash(PCCERT_CONTEXT Context, DWORD Property, const BYTE *Hash, DWORD Length)
{
    BYTE Value[SHA256_SIZE];
    DWORD Size = sizeof(Value);

    assert(Length <= sizeof(Value));
    return CertGetCertificateContextProperty(Context, Property, Value, &Size) && Size == Length &&
           !memcmp(Value, Hash, Length);
}

static BOOL
CertMatchesHashBlob(PCCERT_CONTEXT Context, DWORD Property, const CRYPT_HASH_BLOB *Hash, DWORD Length)
{
    return Hash && Hash->cbData == Length && CertMatchesHash(Context, Property, Hash->pbData, Length);
}

static BOOL
CertMatchesBothHashes(PCCERT_CONTEXT Context, const CRYPT_HASH_BLOB *Hashes)
{
    if (!Hashes || Hashes->cbData != SHA1_SIZE + SHA256_SIZE)
        return FALSE;
    return CertMatchesHash(Context, CERT_SHA1_HASH_PROP_ID, Hashes->pbData, SHA1_SIZE) &&
           CertMatchesHash(Context, CERT_SHA256_HASH_PROP_ID, Hashes->pbData + SHA1_SIZE, SHA256_SIZE);
}

static BOOL
CertMatchesKeySpec(PCCERT_CONTEXT Context, const DWORD *KeySpec)
{
    DWORD Value, Size = sizeof(Value);

    return KeySpec && CertGetCertificateContextProperty(Context, CERT_KEY_SPEC_PROP_ID, &Value, &Size) &&
           Value == *KeySpec;
}

static BOOL
CertMatchesAttributes(PCCERT_CONTEXT Context, const CERT_SEARCH *Search)
{
    const BOOL Issuer = (Search->Type & 0xffff) == CERT_INFO_ISSUER_FLAG;
    CERT_NAME_BLOB *Name = Issuer ? &Context->pCertInfo->Issuer : &Context->pCertInfo->Subject;

    return Search->Parameter && GET_CERT_ENCODING_TYPE(Search->Encoding) == Context->dwCertEncodingType &&
           CertIsRDNAttrsInCertificateName(Search->Encoding, Search->Flags, Name, (CERT_RDN *)Search->Parameter);
}

static CERT_ENHKEY_USAGE *
CertReadUsage(PCCERT_CONTEXT Context, DWORD Source)
{
    CERT_ENHKEY_USAGE *Usage;
    DWORD Size = 0;

    if (!CertGetEnhancedKeyUsage(Context, Source, NULL, &Size) || !(Usage = CryptMemAlloc(Size)))
        return NULL;
    if (CertGetEnhancedKeyUsage(Context, Source, Usage, &Size))
        return Usage;
    CryptMemFree(Usage);
    return NULL;
}

static BOOL
CertUsageContains(const CERT_ENHKEY_USAGE *Usage, const char *Identifier)
{
    DWORD i;

    for (i = 0; Usage && i < Usage->cUsageIdentifier; i++)
    {
        if (!strcmp(Usage->rgpszUsageIdentifier[i], Identifier))
            return TRUE;
    }
    return FALSE;
}

static BOOL
CertMatchesUsage(PCCERT_CONTEXT Context, DWORD Flags, const CERT_ENHKEY_USAGE *Wanted)
{
    const BOOL Valid = (Flags & CERT_FIND_VALID_ENHKEY_USAGE_FLAG) != 0;
    const BOOL Any = (Flags & CERT_FIND_OR_ENHKEY_USAGE_FLAG) != 0;
    CERT_ENHKEY_USAGE *Extension = NULL, *Property = NULL;
    BOOL HasExtension, HasProperty, Matches;
    DWORD i;

    if (Valid && !Wanted)
        return FALSE;
    HasExtension = (Valid || !(Flags & CERT_FIND_PROP_ONLY_ENHKEY_USAGE_FLAG)) &&
                   CertHasExtension(Context, szOID_ENHANCED_KEY_USAGE);
    HasProperty = (Valid || !(Flags & CERT_FIND_EXT_ONLY_ENHKEY_USAGE_FLAG)) &&
                  CertHasProperty(Context, CERT_ENHKEY_USAGE_PROP_ID);
    if (!Valid && (Flags & CERT_FIND_NO_ENHKEY_USAGE_FLAG))
        return !HasExtension && !HasProperty;
    if (!HasExtension && !HasProperty)
        return Valid || (Flags & CERT_FIND_OPTIONAL_ENHKEY_USAGE_FLAG);
    if (!Wanted || !Wanted->cUsageIdentifier)
        return TRUE;

    if (HasExtension)
        Extension = CertReadUsage(Context, CERT_FIND_EXT_ONLY_ENHKEY_USAGE_FLAG);
    if (HasProperty)
        Property = CertReadUsage(Context, CERT_FIND_PROP_ONLY_ENHKEY_USAGE_FLAG);
    Matches = !Any;
    for (i = 0; i < Wanted->cUsageIdentifier && Matches != Any; i++)
    {
        const BOOL InExtension = CertUsageContains(Extension, Wanted->rgpszUsageIdentifier[i]);
        const BOOL InProperty = CertUsageContains(Property, Wanted->rgpszUsageIdentifier[i]);

        if (Valid)
            Matches = (!HasExtension || InExtension) && (!HasProperty || InProperty);
        else
            Matches = InExtension || InProperty;
    }
    CryptMemFree(Extension);
    CryptMemFree(Property);
    return Matches;
}

static BOOL
CertMatchesSearch(PCCERT_CONTEXT Context, const CERT_SEARCH *Search)
{
    const void *Parameter = Search->Parameter;

    switch (Search->Type >> CERT_COMPARE_SHIFT)
    {
        case CERT_COMPARE_ATTR:
            return CertMatchesAttributes(Context, Search);
        case CERT_COMPARE_PROPERTY:
            return Parameter && CertHasProperty(Context, *(const DWORD *)Parameter);
        case CERT_COMPARE_KEY_SPEC:
            return CertMatchesKeySpec(Context, Parameter);
        case CERT_COMPARE_ENHKEY_USAGE:
            return CertMatchesUsage(Context, Search->Flags, Parameter);
        case CERT_COMPARE_CROSS_CERT_DIST_POINTS:
            return CertHasExtension(Context, szOID_CROSS_CERT_DIST_POINTS) ||
                   CertHasProperty(Context, CERT_CROSS_CERT_DIST_POINTS_PROP_ID);
        case CERT_COMPARE_SUBJECT_INFO_ACCESS:
            return CertHasExtension(Context, szOID_SUBJECT_INFO_ACCESS) ||
                   CertHasProperty(Context, CERT_SUBJECT_INFO_ACCESS_PROP_ID);
        case CERT_COMPARE_PUBKEY_MD5_HASH:
            return CertMatchesHashBlob(Context, CERT_SUBJECT_PUBLIC_KEY_MD5_HASH_PROP_ID, Parameter, 16);
        case CERT_COMPARE_HASH_STR:
            return CertMatchesHashBlob(Context, CERT_SHA1_HASH_PROP_ID, &Search->Hash, SHA1_SIZE);
        case CERT_COMPARE_HAS_PRIVATE_KEY:
            return CertHasProperty(Context, CERT_KEY_PROV_INFO_PROP_ID) ||
                   CertHasProperty(Context, CERT_KEY_CONTEXT_PROP_ID) ||
                   CertHasProperty(Context, CERT_KEY_SPEC_PROP_ID);
        case CERT_COMPARE_SHA256_HASH:
            return CertMatchesHashBlob(Context, CERT_SHA256_HASH_PROP_ID, Parameter, SHA256_SIZE);
        case CERT_COMPARE_SHA1_SHA256_HASH:
            return CertMatchesBothHashes(Context, Parameter);
        default:
            return FALSE;
    }
}

PCCERT_CONTEXT
CertFindBySearchType(HCERTSTORE Store, DWORD Encoding, DWORD Flags, DWORD Type, const void *Parameter,
                     PCCERT_CONTEXT Previous)
{
    CERT_SEARCH Search = { Encoding, Flags, Type, Parameter };
    PCCERT_CONTEXT Context = Previous;

    if (Type >> CERT_COMPARE_SHIFT == CERT_COMPARE_HASH_STR)
    {
        Search.Hash.cbData = sizeof(Search.HashBytes);
        Search.Hash.pbData = Search.HashBytes;
        if (!Parameter || !CryptStringToBinaryW(Parameter, 0, CRYPT_STRING_HEXRAW, Search.HashBytes,
                                                &Search.Hash.cbData, NULL, NULL))
            Search.Hash.cbData = 0;
        assert(Search.Hash.cbData <= sizeof(Search.HashBytes));
    }
    while ((Context = CertEnumCertificatesInStore(Store, Context)))
    {
        if (CertMatchesSearch(Context, &Search))
            return Context;
    }
    return NULL;
}
