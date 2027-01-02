/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests the encoding of S/MIME capabilities by number and by name
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>

START_TEST(SmimeCapabilities)
{
    static const BYTE Expected[] = { 0x30, 0x14, 0x30, 0x0B, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x01, 0x2A, 0x30, 0x05, 0x06, 0x03, 0x2A, 0x03, 0x04 };
    static const PCSTR Types[] = { PKCS_SMIME_CAPABILITIES, szOID_RSA_SMIMECapabilities };
    CRYPT_SMIME_CAPABILITY Capability[] = { { (PSTR)szOID_NIST_AES256_CBC }, { (PSTR)"1.2.3.4" } };
    CRYPT_SMIME_CAPABILITIES Capabilities = { _countof(Capability), Capability }, *Decoded;
    BYTE Buffer[64];
    DWORD i, Size;
    BOOL Result;

    for (i = 0; i < _countof(Types); i++)
    {
        Size = 0;
        Result = CryptEncodeObjectEx(X509_ASN_ENCODING, Types[i], &Capabilities, 0, NULL, NULL, &Size);
        ok(Result, "%lu: error %lx\n", i, GetLastError());
        ok(Size == sizeof(Expected), "%lu: size %lu\n", i, Size);
        Size = sizeof(Buffer);
        Result = CryptEncodeObjectEx(X509_ASN_ENCODING, Types[i], &Capabilities, 0, NULL, Buffer, &Size);
        ok(Result, "%lu: error %lx\n", i, GetLastError());
        ok(Result && Size == sizeof(Expected) && memcmp(Buffer, Expected, Size) == 0, "%lu: wrong data, size %lu\n", i, Size);
        Result = CryptDecodeObjectEx(X509_ASN_ENCODING, Types[i], Expected, sizeof(Expected), CRYPT_DECODE_ALLOC_FLAG, NULL, &Decoded, &Size);
        ok(Result, "%lu: error %lx\n", i, GetLastError());
        if (!Result)
            continue;
        ok(Decoded->cCapability == 2, "%lu: %lu capabilities\n", i, Decoded->cCapability);
        ok(Decoded->cCapability == 2 && strcmp(Decoded->rgCapability[0].pszObjId, szOID_NIST_AES256_CBC) == 0 && strcmp(Decoded->rgCapability[1].pszObjId, "1.2.3.4") == 0, "%lu: wrong identifiers\n", i);
        LocalFree(Decoded);
    }
}
