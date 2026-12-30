/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Object identifiers with components of up to 32 bits and more in a statement type
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>
#include <wintrust.h>

typedef BOOL (WINAPI *PFN_DECODE)(DWORD, LPCSTR, const BYTE *, DWORD, DWORD, void *, DWORD *);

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
    };
    PFN_DECODE pDecode = (PFN_DECODE)GetProcAddress(GetModuleHandleW(L"wintrust.dll"), "WVTAsn1SpcStatementTypeDecode");
    ULONG i;

    if (!pDecode)
    {
        skip("WVTAsn1SpcStatementTypeDecode not exported\n");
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
    }
}
