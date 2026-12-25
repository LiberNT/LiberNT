/*
 * PROJECT:     LiberNT bcrypt
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Encrypt and decrypt data with an RSA key
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdarg.h>
#include "ntstatus.h"
#include "windef.h"
#include "winbase.h"
#include "bcrypt.h"
#include "symcrypt.h"
#include "rsaencrypt.h"

#define RSA_PADDING_FLAGS (BCRYPT_PAD_NONE | BCRYPT_PAD_PKCS1 | BCRYPT_PAD_OAEP)

static NTSTATUS
RsaConvertError(SYMCRYPT_ERROR Error)
{
    switch (Error)
    {
        case SYMCRYPT_NO_ERROR:
            return STATUS_SUCCESS;
        case SYMCRYPT_BUFFER_TOO_SMALL:
            return STATUS_BUFFER_TOO_SMALL;
        case SYMCRYPT_MEMORY_ALLOCATION_FAILURE:
            return STATUS_NO_MEMORY;
        case SYMCRYPT_HARDWARE_FAILURE:
            return STATUS_INTERNAL_ERROR;
        default:
            return STATUS_INVALID_PARAMETER;
    }
}

static NTSTATUS
RsaDecryptRaw(const RSA_REQUEST *Request, ULONG *Size)
{
    if (Request->InputSize % Request->KeySize)
        return STATUS_INVALID_PARAMETER;
    *Size = Request->KeySize;
    if (!Request->Output)
        return STATUS_SUCCESS;
    if (Request->OutputSize < Request->KeySize)
        return STATUS_INVALID_PARAMETER;
    return RsaConvertError(SymCryptRsaRawDecrypt(Request->Key, Request->Input, Request->InputSize,
                                                 SYMCRYPT_NUMBER_FORMAT_MSB_FIRST, 0, Request->Output,
                                                 Request->KeySize));
}

static NTSTATUS
RsaDecryptPadded(const RSA_REQUEST *Request, ULONG *Size)
{
    const BCRYPT_OAEP_PADDING_INFO *Padding = Request->Padding;
    const SYMCRYPT_HASH *Hash;
    SYMCRYPT_ERROR Error;
    SIZE_T Written = 0;
    NTSTATUS Status;

    if (Request->Flags & BCRYPT_PAD_PKCS1)
    {
        Error = SymCryptRsaPkcs1Decrypt(Request->Key, Request->Input, Request->InputSize,
                                        SYMCRYPT_NUMBER_FORMAT_MSB_FIRST, 0, Request->Output, Request->OutputSize,
                                        &Written);
    }
    else
    {
        Hash = Padding ? get_hash_from_str(Padding->pszAlgId) : NULL;
        if (!Hash)
            return STATUS_INVALID_PARAMETER;
        Error = SymCryptRsaOaepDecrypt(Request->Key, Request->Input, Request->InputSize,
                                       SYMCRYPT_NUMBER_FORMAT_MSB_FIRST, Hash, Padding->pbLabel, Padding->cbLabel, 0,
                                       Request->Output, Request->OutputSize, &Written);
    }
    Status = RsaConvertError(Error);
    if (Status == STATUS_SUCCESS || Status == STATUS_BUFFER_TOO_SMALL)
    {
        assert(Written <= Request->KeySize);
        *Size = (ULONG)Written;
    }
    return Status;
}

NTSTATUS
RsaDecryptData(const RSA_REQUEST *Request, ULONG *Size)
{
    assert(Request->Key);
    assert(Request->KeySize);
    *Size = 0;
    if (Request->Flags & ~RSA_PADDING_FLAGS)
        return STATUS_INVALID_PARAMETER;
    if (Request->Flags & (BCRYPT_PAD_PKCS1 | BCRYPT_PAD_OAEP))
        return RsaDecryptPadded(Request, Size);
    return RsaDecryptRaw(Request, Size);
}

static NTSTATUS
RsaEncryptOaep(const RSA_REQUEST *Request)
{
    const BCRYPT_OAEP_PADDING_INFO *Padding = Request->Padding;
    const SYMCRYPT_HASH *Hash = Padding ? get_hash_from_str(Padding->pszAlgId) : NULL;
    SIZE_T Written;

    if (!Hash)
        return STATUS_INVALID_PARAMETER;
    return RsaConvertError(SymCryptRsaOaepEncrypt(Request->Key, Request->Input, Request->InputSize, Hash,
                                                  Padding->pbLabel, Padding->cbLabel, 0,
                                                  SYMCRYPT_NUMBER_FORMAT_MSB_FIRST, Request->Output, Request->KeySize,
                                                  &Written));
}

NTSTATUS
RsaEncryptData(const RSA_REQUEST *Request, ULONG *Size)
{
    SIZE_T Written;

    assert(Request->Key);
    assert(Request->KeySize);
    *Size = Request->KeySize;
    if (Request->Flags & ~RSA_PADDING_FLAGS)
        return STATUS_INVALID_PARAMETER;
    if (!Request->Output)
        return STATUS_SUCCESS;
    if (Request->OutputSize < Request->KeySize)
        return STATUS_BUFFER_TOO_SMALL;
    if (Request->Flags & BCRYPT_PAD_PKCS1)
    {
        return RsaConvertError(SymCryptRsaPkcs1Encrypt(Request->Key, Request->Input, Request->InputSize, 0,
                                                       SYMCRYPT_NUMBER_FORMAT_MSB_FIRST, Request->Output,
                                                       Request->KeySize, &Written));
    }
    if (Request->Flags & BCRYPT_PAD_OAEP)
        return RsaEncryptOaep(Request);
    if (Request->InputSize % Request->KeySize)
        return STATUS_INVALID_PARAMETER;
    return RsaConvertError(SymCryptRsaRawEncrypt(Request->Key, Request->Input, Request->InputSize,
                                                 SYMCRYPT_NUMBER_FORMAT_MSB_FIRST, 0, Request->Output,
                                                 Request->KeySize));
}
