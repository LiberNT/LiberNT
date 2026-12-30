/*
 * PROJECT:     LiberNT crypt32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sign with keys of a CSP or of a CNG key storage provider
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <ncrypt.h>
#include <assert.h>
#include "crypt32_private.h"

#define MAXIMUM_HASH_SIZE 64

static const struct
{
    ALG_ID Algorithm;
    const WCHAR *Name;
} CryptHashNames[] =
{
    { CALG_MD5, BCRYPT_MD5_ALGORITHM },
    { CALG_SHA1, BCRYPT_SHA1_ALGORITHM },
    { CALG_SHA_256, BCRYPT_SHA256_ALGORITHM },
    { CALG_SHA_384, BCRYPT_SHA384_ALGORITHM },
    { CALG_SHA_512, BCRYPT_SHA512_ALGORITHM }
};

static BOOL
CryptIsStoredKey(HCRYPTPROV_OR_NCRYPT_KEY_HANDLE Key)
{
    return Key && NCryptIsKeyHandle(Key);
}

static BOOL
CryptReturnStatus(SECURITY_STATUS Status)
{
    if (Status == ERROR_SUCCESS)
        return TRUE;
    SetLastError(Status == NTE_BUFFER_TOO_SMALL ? ERROR_MORE_DATA : (DWORD)Status);
    return FALSE;
}

static BOOL
CryptIsStoredRsaKey(NCRYPT_KEY_HANDLE Key)
{
    WCHAR Group[16];
    DWORD Size;

    return NCryptGetProperty(Key, NCRYPT_ALGORITHM_GROUP_PROPERTY, (BYTE *)Group, sizeof(Group), &Size, 0) ==
           ERROR_SUCCESS && !wcscmp(Group, NCRYPT_RSA_ALGORITHM_GROUP);
}

static const WCHAR *
CryptGetHashName(HCRYPTHASH Hash)
{
    ALG_ID Algorithm;
    DWORD Index, Size = sizeof(Algorithm);

    if (!CryptGetHashParam(Hash, HP_ALGID, (BYTE *)&Algorithm, &Size, 0))
        return NULL;
    for (Index = 0; Index < ARRAY_SIZE(CryptHashNames); Index++)
    {
        if (CryptHashNames[Index].Algorithm == Algorithm)
            return CryptHashNames[Index].Name;
    }
    SetLastError(NTE_BAD_ALGID);
    return NULL;
}

static void
CryptReverse(BYTE *Data, DWORD Size)
{
    DWORD Index;
    BYTE Value;

    for (Index = 0; Index < Size / 2; Index++)
    {
        Value = Data[Index];
        Data[Index] = Data[Size - Index - 1];
        Data[Size - Index - 1] = Value;
    }
}

static BOOL
CryptSignWithStoredKey(NCRYPT_KEY_HANDLE Key, HCRYPTHASH Hash, BYTE *Signature, DWORD *Size)
{
    BCRYPT_PKCS1_PADDING_INFO Padding;
    BYTE Value[MAXIMUM_HASH_SIZE];
    DWORD ValueSize = sizeof(Value), Written = 0;
    SECURITY_STATUS Status;

    /* TODO: signatures with elliptic curve keys */
    if (!CryptIsStoredRsaKey(Key))
        return CryptReturnStatus(NTE_NOT_SUPPORTED);
    Padding.pszAlgId = CryptGetHashName(Hash);
    if (!Padding.pszAlgId || !CryptGetHashParam(Hash, HP_HASHVAL, Value, &ValueSize, 0))
        return FALSE;
    Status = NCryptSignHash(Key, &Padding, Value, ValueSize, Signature, Signature ? *Size : 0, &Written,
                            BCRYPT_PAD_PKCS1);
    if (Status == ERROR_SUCCESS || Status == NTE_BUFFER_TOO_SMALL)
        *Size = Written;
    if (Status == ERROR_SUCCESS && Signature)
        CryptReverse(Signature, Written);
    return CryptReturnStatus(Status);
}

BOOL
CryptSignHashWithKey(HCRYPTPROV_OR_NCRYPT_KEY_HANDLE Key, DWORD KeySpec, HCRYPTHASH Hash, BYTE *Signature, DWORD *Size)
{
    assert(Hash);
    assert(Size);
    if (CryptIsStoredKey(Key))
        return CryptSignWithStoredKey(Key, Hash, Signature, Size);
    return CryptSignHashW(Hash, KeySpec, NULL, 0, Signature, Size);
}

HCRYPTPROV
CryptGetHashProvider(HCRYPTPROV_OR_NCRYPT_KEY_HANDLE Key, ALG_ID Algorithm)
{
    return CryptIsStoredKey(Key) ? I_CryptGetDefaultCryptProv(Algorithm) : Key;
}

void
CryptReleaseSigningKey(HCRYPTPROV_OR_NCRYPT_KEY_HANDLE Key)
{
    if (CryptIsStoredKey(Key))
        NCryptFreeObject(Key);
    else
        CryptReleaseContext(Key, 0);
}

static BOOL
CryptBuildPublicKeyInfo(const BYTE *Key, DWORD KeySize, CERT_PUBLIC_KEY_INFO *Info, DWORD *Size)
{
    const DWORD Needed = sizeof(*Info) + sizeof(szOID_RSA_RSA) + KeySize;
    const DWORD Available = *Size;
    BYTE *Next;

    *Size = Needed;
    if (!Info)
        return TRUE;
    if (Available < Needed)
    {
        SetLastError(ERROR_MORE_DATA);
        return FALSE;
    }
    Next = (BYTE *)(Info + 1);
    ZeroMemory(Info, sizeof(*Info));
    Info->Algorithm.pszObjId = (char *)Next;
    memcpy(Next, szOID_RSA_RSA, sizeof(szOID_RSA_RSA));
    Next += sizeof(szOID_RSA_RSA);
    Info->PublicKey.cbData = KeySize;
    Info->PublicKey.pbData = Next;
    memcpy(Next, Key, KeySize);
    assert(Next + KeySize == (BYTE *)Info + Needed);
    return TRUE;
}

BOOL
CryptExportStoredPublicKey(HCRYPTPROV_OR_NCRYPT_KEY_HANDLE Key, CERT_PUBLIC_KEY_INFO *Info, DWORD *Size, BOOL *Success)
{
    BYTE *Blob = NULL, *Encoded = NULL;
    DWORD BlobSize = 0, EncodedSize;
    SECURITY_STATUS Status;

    if (!CryptIsStoredKey(Key))
        return FALSE;
    *Success = FALSE;
    /* TODO: public keys of elliptic curves */
    Status = CryptIsStoredRsaKey(Key) ? ERROR_SUCCESS : NTE_NOT_SUPPORTED;
    if (Status == ERROR_SUCCESS)
        Status = NCryptExportKey(Key, 0, LEGACY_RSAPUBLIC_BLOB, NULL, NULL, 0, &BlobSize, 0);
    if (Status == ERROR_SUCCESS && !(Blob = CryptMemAlloc(BlobSize)))
        Status = NTE_NO_MEMORY;
    if (Status == ERROR_SUCCESS)
        Status = NCryptExportKey(Key, 0, LEGACY_RSAPUBLIC_BLOB, NULL, Blob, BlobSize, &BlobSize, 0);
    if (CryptReturnStatus(Status) &&
        CryptEncodeObjectEx(X509_ASN_ENCODING, RSA_CSP_PUBLICKEYBLOB, Blob, CRYPT_ENCODE_ALLOC_FLAG, NULL, &Encoded,
                            &EncodedSize))
        *Success = CryptBuildPublicKeyInfo(Encoded, EncodedSize, Info, Size);
    LocalFree(Encoded);
    CryptMemFree(Blob);
    return TRUE;
}
