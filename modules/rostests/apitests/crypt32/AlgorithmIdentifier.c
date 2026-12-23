/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests encoding and decoding algorithm identifiers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>

#define SHA256_OID "2.16.840.1.101.3.4.2.1"
#define SHA256_DER 0x06, 0x09, 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01

static const BYTE WithNull[] = { 0x30, 0x0d, SHA256_DER, 0x05, 0x00 };
static const BYTE WithoutParameters[] = { 0x30, 0x0b, SHA256_DER };
static const BYTE WithOctets[] = { 0x30, 0x0f, SHA256_DER, 0x04, 0x02, 0x01, 0x02 };
static const BYTE WithTail[] = { 0x30, 0x0d, SHA256_DER, 0x05, 0x00, 0x09 };
static const BYTE WrongTag[] = { 0x31, 0x0d, SHA256_DER, 0x05, 0x00 };
static const BYTE TwoParameters[] = { 0x30, 0x0f, SHA256_DER, 0x05, 0x00, 0x05, 0x00 };
static const BYTE Truncated[] = { 0x30, 0x0d, 0x06, 0x09, 0x60 };
static const BYTE Empty[] = { 0x30, 0x00 };

static
VOID
Test_Decode(VOID)
{
    static const struct
    {
        const char *Name;
        const BYTE *Data;
        DWORD Size;
        DWORD Error;
        DWORD Parameters;
    } Tests[] =
    {
        { "null", WithNull, sizeof(WithNull), 0, 2 },
        { "no parameters", WithoutParameters, sizeof(WithoutParameters), 0, 0 },
        { "octets", WithOctets, sizeof(WithOctets), 0, 4 },
        { "tail", WithTail, sizeof(WithTail), 0, 2 },
        { "wrong tag", WrongTag, sizeof(WrongTag), CRYPT_E_ASN1_BADTAG, 0 },
        { "two parameters", TwoParameters, sizeof(TwoParameters), CRYPT_E_ASN1_CORRUPT, 0 },
        { "truncated", Truncated, sizeof(Truncated), CRYPT_E_ASN1_EOD, 0 },
        { "empty", Empty, sizeof(Empty), CRYPT_E_ASN1_EOD, 0 }
    };
    CRYPT_ALGORITHM_IDENTIFIER *Info;
    DWORD Size, Needed, Error;
    BOOL Result;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%s", Tests[i].Name);
        Needed = 0;
        SetLastError(0xdeadbeef);
        Result = CryptDecodeObjectEx(X509_ASN_ENCODING, X509_ALGORITHM_IDENTIFIER, Tests[i].Data, Tests[i].Size, 0,
                                     NULL, NULL, &Needed);
        Error = GetLastError();
        ok(Result == !Tests[i].Error, "size returned %d, error 0x%lx\n", Result, Error);
        if (Tests[i].Error)
        {
            ok(Error == Tests[i].Error, "error 0x%lx, expected 0x%lx\n", Error, Tests[i].Error);
            winetest_pop_context();
            continue;
        }
        ok(Needed >= sizeof(*Info) + sizeof(SHA256_OID) + Tests[i].Parameters, "size %lu\n", Needed);
        Info = NULL;
        Size = 0;
        Result = CryptDecodeObjectEx(X509_ASN_ENCODING, X509_ALGORITHM_IDENTIFIER, Tests[i].Data, Tests[i].Size,
                                     CRYPT_DECODE_ALLOC_FLAG, NULL, &Info, &Size);
        ok(Result, "decode failed, error 0x%lx\n", GetLastError());
        ok(Size == Needed, "size %lu, expected %lu\n", Size, Needed);
        if (Info)
        {
            ok(!strcmp(Info->pszObjId, SHA256_OID), "identifier %s\n", Info->pszObjId);
            ok(Info->Parameters.cbData == Tests[i].Parameters, "%lu bytes\n", Info->Parameters.cbData);
            ok(!memcmp(Info->Parameters.pbData, WithoutParameters == Tests[i].Data ? NULL : Tests[i].Data + 13,
                       Info->Parameters.cbData), "wrong parameters\n");
            Size = Needed - 1;
            SetLastError(0xdeadbeef);
            Result = CryptDecodeObjectEx(X509_ASN_ENCODING, X509_ALGORITHM_IDENTIFIER, Tests[i].Data, Tests[i].Size,
                                         0, NULL, Info, &Size);
            ok(!Result && GetLastError() == ERROR_MORE_DATA, "small buffer returned %d, error %lu\n", Result,
               GetLastError());
            ok(Size == Needed, "small buffer: size %lu, expected %lu\n", Size, Needed);
            LocalFree(Info);
        }
        winetest_pop_context();
    }
}

static
VOID
Test_Encode(VOID)
{
    static BYTE Octets[] = { 0x04, 0x02, 0x01, 0x02 };
    static const BYTE NoIdentifier[] = { 0x30, 0x02, 0x06, 0x00 };
    static const struct
    {
        const char *Name;
        const char *Identifier;
        DWORD Parameters;
        const BYTE *Data;
        DWORD Size;
        DWORD Error;
    } Tests[] =
    {
        { "no parameters", SHA256_OID, 0, WithNull, sizeof(WithNull), 0 },
        { "octets", SHA256_OID, sizeof(Octets), WithOctets, sizeof(WithOctets), 0 },
        { "no identifier", NULL, 0, NoIdentifier, sizeof(NoIdentifier), 0 },
        { "empty identifier", "", 0, NULL, 0, E_INVALIDARG }
    };
    CRYPT_ALGORITHM_IDENTIFIER Info;
    BYTE Buffer[64];
    BOOL Result;
    DWORD Size, Error;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%s", Tests[i].Name);
        Info.pszObjId = (LPSTR)Tests[i].Identifier;
        Info.Parameters.cbData = Tests[i].Parameters;
        Info.Parameters.pbData = Tests[i].Parameters ? Octets : NULL;
        Size = sizeof(Buffer);
        SetLastError(0xdeadbeef);
        Result = CryptEncodeObjectEx(X509_ASN_ENCODING, X509_ALGORITHM_IDENTIFIER, &Info, 0, NULL, Buffer, &Size);
        Error = GetLastError();
        ok(Result == !Tests[i].Error, "returned %d, error 0x%lx\n", Result, Error);
        if (Tests[i].Error)
            ok(Error == Tests[i].Error, "error 0x%lx, expected 0x%lx\n", Error, Tests[i].Error);
        else
        {
            ok(Size == Tests[i].Size, "size %lu, expected %lu\n", Size, Tests[i].Size);
            ok(!memcmp(Buffer, Tests[i].Data, Tests[i].Size), "wrong encoding\n");
        }
        winetest_pop_context();
    }
}

START_TEST(AlgorithmIdentifier)
{
    Test_Decode();
    Test_Encode();
}
