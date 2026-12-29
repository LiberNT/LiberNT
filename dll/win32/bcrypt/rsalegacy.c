/*
 * PROJECT:     LiberNT bcrypt
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Export RSA keys as CryptoAPI key blobs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdarg.h>
#include "ntstatus.h"
#include "windef.h"
#include "winbase.h"
#include "wincrypt.h"
#include "winerror.h"
#include "bcrypt.h"
#include "symcrypt.h"
#include "rsalegacy.h"

#define RSA_PUBLIC_MAGIC 0x31415352
#define RSA_PRIVATE_MAGIC 0x32415352

static SYMCRYPT_ERROR
RsaCopyPrivateValues(PCSYMCRYPT_RSAKEY Key, UCHAR *Values, ULONG ModulusSize)
{
    ULONG HalfSize = ModulusSize / 2;
    UCHAR *Exponents[2] = { Values, Values + HalfSize };
    SIZE_T Sizes[2] = { HalfSize, HalfSize };
    UCHAR *Coefficient = Values + 2 * HalfSize;
    UCHAR *PrivateExponent = Values + 3 * HalfSize;

    return SymCryptRsakeyGetCrtValue(Key, Exponents, Sizes, ARRAYSIZE(Exponents), Coefficient, HalfSize,
                                     PrivateExponent, ModulusSize, SYMCRYPT_NUMBER_FORMAT_LSB_FIRST, 0);
}

NTSTATUS
RsaExportLegacyKey(PCSYMCRYPT_RSAKEY Key, BOOL Private, UCHAR *Output, ULONG OutputSize, ULONG *Size)
{
    ULONG ModulusSize = SymCryptRsakeySizeofModulus(Key);
    ULONG HalfSize = ModulusSize / 2;
    ULONG Required = sizeof(BLOBHEADER) + sizeof(RSAPUBKEY) + ModulusSize;
    BLOBHEADER *Header = (BLOBHEADER *)Output;
    RSAPUBKEY *PublicKey = (RSAPUBKEY *)(Header + 1);
    UCHAR *Modulus = (UCHAR *)(PublicKey + 1);
    UCHAR *Primes[2];
    SIZE_T PrimeSizes[2];
    SYMCRYPT_ERROR Error;
    UINT64 Exponent;

    assert(Key);
    assert(Size);
    if (ModulusSize % 2)
        return STATUS_NOT_SUPPORTED;
    if (Private && (SymCryptRsakeySizeofPrime(Key, 0) != HalfSize || SymCryptRsakeySizeofPrime(Key, 1) != HalfSize))
        return STATUS_NOT_SUPPORTED;
    if (Private)
        Required += 7 * HalfSize;
    *Size = Required;
    if (!Output)
        return STATUS_SUCCESS;
    if (OutputSize < Required)
        return NTE_BUFFER_TOO_SMALL;
    Primes[0] = Modulus + ModulusSize;
    Primes[1] = Primes[0] + HalfSize;
    PrimeSizes[0] = PrimeSizes[1] = HalfSize;
    Error = SymCryptRsakeyGetValue(Key, Modulus, ModulusSize, &Exponent, 1, Primes, PrimeSizes, Private ? 2 : 0,
                                   SYMCRYPT_NUMBER_FORMAT_LSB_FIRST, 0);
    if (!Error && Private)
        Error = RsaCopyPrivateValues(Key, Primes[1] + HalfSize, ModulusSize);
    if (!Error && Exponent > MAXDWORD)
        return STATUS_NOT_SUPPORTED;
    if (Error)
        return STATUS_INTERNAL_ERROR;
    Header->bType = Private ? PRIVATEKEYBLOB : PUBLICKEYBLOB;
    Header->bVersion = CUR_BLOB_VERSION;
    Header->reserved = 0;
    Header->aiKeyAlg = CALG_RSA_KEYX;
    PublicKey->magic = Private ? RSA_PRIVATE_MAGIC : RSA_PUBLIC_MAGIC;
    PublicKey->bitlen = SymCryptRsakeyModulusBits(Key);
    PublicKey->pubexp = (DWORD)Exponent;
    return STATUS_SUCCESS;
}
