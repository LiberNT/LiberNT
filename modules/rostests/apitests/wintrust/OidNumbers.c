/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Object identifiers with numbers of up to 32 bits and more in a statement type
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>
#include <wintrust.h>

typedef BOOL (WINAPI *PFN_DECODE)(DWORD, LPCSTR, const BYTE *, DWORD, DWORD, void *, DWORD *);
typedef BOOL (WINAPI *PFN_ENCODE)(DWORD, LPCSTR, const void *, BYTE *, DWORD *);

static
VOID
CheckEncode(PFN_ENCODE pEncode, const char *Name, const char *Text, const BYTE *Expected, DWORD Size)
{
    LPSTR Identifier = (LPSTR)Text;
    SPC_STATEMENT_TYPE Statement = { 1, &Identifier };
    BYTE Encoded[32];
    DWORD Needed = sizeof(Encoded);
    BOOL Result;

    Result = pEncode(X509_ASN_ENCODING, SPC_STATEMENT_TYPE_STRUCT, &Statement, Encoded, &Needed);
    ok(Result, "%s: encode failed 0x%lx\n", Name, GetLastError());
    if (!Result)
        return;
    ok(Needed == Size, "%s: %lu bytes encoded, expected %lu\n", Name, Needed, Size);
    ok(Needed == Size && !memcmp(Encoded, Expected, Size), "%s: wrong encoding\n", Name);
}

START_TEST(OidNumbers)
{
    static const struct
    {
        const char *Name;
        BYTE Data[12];
        DWORD Size;
        const char *Text;
        DWORD Error;
    } Cases[] =
    {
        { "seven digits", { 0x30, 0x06, 0x06, 0x04, 0x2a, 0xff, 0xff, 0x7f }, 8, "1.2.2097151" },
        { "eight digits", { 0x30, 0x07, 0x06, 0x05, 0x2a, 0x84, 0xe2, 0xad, 0x00 }, 9, "1.2.10000000" },
        { "2^31 - 1", { 0x30, 0x08, 0x06, 0x06, 0x2a, 0x87, 0xff, 0xff, 0xff, 0x7f }, 10, "1.2.2147483647" },
        { "2^31", { 0x30, 0x08, 0x06, 0x06, 0x2a, 0x88, 0x80, 0x80, 0x80, 0x00 }, 10, "1.2.-2147483648" },
        { "2^32 - 1", { 0x30, 0x08, 0x06, 0x06, 0x2a, 0x8f, 0xff, 0xff, 0xff, 0x7f }, 10, "1.2.-1" },
        { "2^32", { 0x30, 0x08, 0x06, 0x06, 0x2a, 0x90, 0x80, 0x80, 0x80, 0x00 }, 10, NULL, CRYPT_E_ASN1_LARGE },
        { "2.39", { 0x30, 0x03, 0x06, 0x01, 0x77 }, 5, "2.39" },
        { "2.40", { 0x30, 0x03, 0x06, 0x01, 0x78 }, 5, "2.40" },
        { "2.47", { 0x30, 0x04, 0x06, 0x02, 0x7f, 0x01 }, 6, "2.47.1" },
        { "2.48", { 0x30, 0x05, 0x06, 0x03, 0x81, 0x00, 0x01 }, 7, "2.48.1" },
        { "2.999", { 0x30, 0x05, 0x06, 0x03, 0x88, 0x37, 0x03 }, 7, "2.999.3" },
        { "largest first number", { 0x30, 0x07, 0x06, 0x05, 0x8f, 0xff, 0xff, 0xff, 0x7f }, 9, "2.-81" },
        { "too large first number", { 0x30, 0x07, 0x06, 0x05, 0x90, 0x80, 0x80, 0x80, 0x00 }, 9, NULL, CRYPT_E_ASN1_LARGE },
    };
    PFN_DECODE pDecode = (PFN_DECODE)GetProcAddress(GetModuleHandleW(L"wintrust.dll"), "WVTAsn1SpcStatementTypeDecode");
    PFN_ENCODE pEncode = (PFN_ENCODE)GetProcAddress(GetModuleHandleW(L"wintrust.dll"), "WVTAsn1SpcStatementTypeEncode");
    ULONG i;

    if (!pDecode || !pEncode)
    {
        skip("The statement type coders are not exported\n");
        return;
    }
    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        union
        {
            SPC_STATEMENT_TYPE Statement;
            BYTE Bytes[256];
        } Decoded;
        DWORD Needed = 0, Error, j, Written = 0;
        BOOL Result;

        SetLastError(0xdeadbeef);
        Result = pDecode(X509_ASN_ENCODING, SPC_STATEMENT_TYPE_STRUCT, Cases[i].Data, Cases[i].Size, 0, NULL, &Needed);
        Error = Result ? 0 : GetLastError();
        ok(Error == Cases[i].Error, "%s: size query gave 0x%lx, expected 0x%lx\n", Cases[i].Name, Error, Cases[i].Error);
        if (!Result || Cases[i].Error)
            continue;
        ok(Needed <= sizeof(Decoded) / 2, "%s: %lu bytes needed\n", Cases[i].Name, Needed);
        if (Needed > sizeof(Decoded) / 2)
            continue;

        FillMemory(&Decoded, sizeof(Decoded), 0xa5);
        Result = pDecode(X509_ASN_ENCODING, SPC_STATEMENT_TYPE_STRUCT, Cases[i].Data, Cases[i].Size, 0, &Decoded, &Needed);
        ok(Result, "%s: decode failed 0x%lx\n", Cases[i].Name, GetLastError());
        if (!Result)
            continue;
        for (j = Needed; j < sizeof(Decoded); j++)
            Written += Decoded.Bytes[j] != 0xa5;
        ok(Written == 0, "%s: %lu bytes written past the %lu asked for\n", Cases[i].Name, Written, Needed);
        ok(Decoded.Statement.cKeyPurposeId == 1, "%s: count %lu\n", Cases[i].Name, Decoded.Statement.cKeyPurposeId);
        ok(!strcmp(Decoded.Statement.rgpszKeyPurposeId[0], Cases[i].Text), "%s: text %s\n", Cases[i].Name,
           Decoded.Statement.rgpszKeyPurposeId[0]);
        if (!strchr(Cases[i].Text, '-'))
            CheckEncode(pEncode, Cases[i].Name, Cases[i].Text, Cases[i].Data, Cases[i].Size);
    }
}
