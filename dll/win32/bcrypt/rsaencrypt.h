/*
 * PROJECT:     LiberNT bcrypt
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Encrypt and decrypt data with an RSA key
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _RSA_REQUEST
{
    PSYMCRYPT_RSAKEY Key;
    ULONG KeySize;
    const UCHAR *Input;
    ULONG InputSize;
    UCHAR *Output;
    ULONG OutputSize;
    const BCRYPT_OAEP_PADDING_INFO *Padding;
    ULONG Flags;
} RSA_REQUEST;

const SYMCRYPT_HASH *get_hash_from_str(const WCHAR *str);
NTSTATUS RsaConvertError(SYMCRYPT_ERROR Error);
NTSTATUS RsaDecryptData(const RSA_REQUEST *Request, ULONG *Size);
NTSTATUS RsaEncryptData(const RSA_REQUEST *Request, ULONG *Size);
