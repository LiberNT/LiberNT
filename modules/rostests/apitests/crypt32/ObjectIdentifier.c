/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the text of encoded object identifiers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>

static
VOID
CheckDecoding(VOID)
{
    static const struct
    {
        const char *Name;
        BYTE Data[24];
        DWORD Size;
        const char *Text;
        DWORD Error;
    } Cases[] =
    {
        { "first 0.0", { 0x06, 0x01, 0x00 }, 3, "0.0" },
        { "first 0.39", { 0x06, 0x01, 0x27 }, 3, "0.39" },
        { "first 1.0", { 0x06, 0x01, 0x28 }, 3, "1.0" },
        { "first 1.39", { 0x06, 0x01, 0x4f }, 3, "1.39" },
        { "first 2.0", { 0x06, 0x01, 0x50 }, 3, "2.0" },
        { "first 2.39", { 0x06, 0x01, 0x77 }, 3, "2.39" },
        { "first 2.40", { 0x06, 0x01, 0x78 }, 3, "2.40" },
        { "first 2.47", { 0x06, 0x01, 0x7f }, 3, "2.47" },
        { "first 2.48", { 0x06, 0x02, 0x81, 0x00 }, 4, "2.48" },
        { "first 2.999", { 0x06, 0x02, 0x88, 0x37 }, 4, "2.999" },
        { "2.999.3", { 0x06, 0x03, 0x88, 0x37, 0x03 }, 5, "2.999.3" },
        { "common name", { 0x06, 0x03, 0x55, 0x04, 0x03 }, 5, "2.5.4.3" },
        { "catalog list", { 0x06, 0x0a, 0x2b, 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x0c, 0x01, 0x01 }, 12, "1.3.6.1.4.1.311.12.1.1" },
        { "zero in the middle", { 0x06, 0x03, 0x2a, 0x00, 0x01 }, 5, "1.2.0.1" },
        { "127", { 0x06, 0x02, 0x2a, 0x7f }, 4, "1.2.127" },
        { "128", { 0x06, 0x03, 0x2a, 0x81, 0x00 }, 5, "1.2.128" },
        { "2^31 - 1", { 0x06, 0x06, 0x2a, 0x87, 0xff, 0xff, 0xff, 0x7f }, 8, "1.2.2147483647" },
        { "2^31", { 0x06, 0x06, 0x2a, 0x88, 0x80, 0x80, 0x80, 0x00 }, 8, "1.2.2147483648" },
        { "2^32 - 1", { 0x06, 0x06, 0x2a, 0x8f, 0xff, 0xff, 0xff, 0x7f }, 8, "1.2.4294967295" },
        { "2^32", { 0x06, 0x06, 0x2a, 0x90, 0x80, 0x80, 0x80, 0x00 }, 8, "1.2.4294967296" },
        { "2^64 - 1", { 0x06, 0x0b, 0x2a, 0x81, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f }, 13, "1.2.18446744073709551615" },
        { "2^64", { 0x06, 0x0b, 0x2a, 0x82, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x00 }, 13, "" },
        { "first 2^32", { 0x06, 0x05, 0x90, 0x80, 0x80, 0x80, 0x00 }, 7, "2.4294967216" },
        { "leading zero bits", { 0x06, 0x03, 0x2a, 0x80, 0x01 }, 5, "" },
        { "ends inside a number", { 0x06, 0x02, 0x2a, 0x86 }, 4, "" },
        { "ends inside the first number", { 0x06, 0x01, 0x88 }, 3, "" },
        { "no numbers", { 0x06, 0x00 }, 2, "" },
        { "wrong tag", { 0x04, 0x01, 0x2a }, 3, NULL, CRYPT_E_ASN1_BADTAG },
        { "longer than the data", { 0x06, 0x03, 0x2a }, 3, NULL, CRYPT_E_ASN1_EOD },
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        union
        {
            char *Text;
            BYTE Bytes[256];
        } Decoded;
        DWORD Needed = 0, Size = sizeof(Decoded), Error;
        BYTE *Encoded = NULL;
        BOOL Result;

        SetLastError(0xdeadbeef);
        Result = CryptDecodeObject(X509_ASN_ENCODING, X509_OBJECT_IDENTIFIER, Cases[i].Data, Cases[i].Size, 0, NULL, &Needed);
        Error = Result ? 0 : GetLastError();
        ok(Error == Cases[i].Error, "%s: size query gave 0x%lx, expected 0x%lx\n", Cases[i].Name, Error, Cases[i].Error);
        Decoded.Text = NULL;
        Result = CryptDecodeObject(X509_ASN_ENCODING, X509_OBJECT_IDENTIFIER, Cases[i].Data, Cases[i].Size, 0, &Decoded, &Size);
        Error = Result ? 0 : GetLastError();
        ok(Error == Cases[i].Error, "%s: decoding gave 0x%lx, expected 0x%lx\n", Cases[i].Name, Error, Cases[i].Error);
        if (!Result || Cases[i].Error)
            continue;
        ok(Decoded.Text != NULL, "%s: no text\n", Cases[i].Name);
        if (!Decoded.Text)
            continue;
        ok(!strcmp(Decoded.Text, Cases[i].Text), "%s: text %s, expected %s\n", Cases[i].Name, Decoded.Text, Cases[i].Text);
        ok(Needed >= sizeof(char *) + strlen(Decoded.Text) + 1, "%s: %lu bytes needed\n", Cases[i].Name, Needed);

        if (!*Cases[i].Text)
            continue;
        SetLastError(0xdeadbeef);
        Result = CryptEncodeObjectEx(X509_ASN_ENCODING, X509_OBJECT_IDENTIFIER, &Cases[i].Text, CRYPT_ENCODE_ALLOC_FLAG, NULL, &Encoded, &Size);
        ok(Result, "%s: encoding failed with 0x%lx\n", Cases[i].Name, GetLastError());
        if (!Result)
            continue;
        ok(Size == Cases[i].Size && !memcmp(Encoded, Cases[i].Data, Size), "%s: %lu bytes encoded, %02x %02x %02x %02x %02x\n",
           Cases[i].Name, Size, Encoded[0], Encoded[1], Encoded[2], Encoded[3], Encoded[4]);
        LocalFree(Encoded);
    }
}

static
VOID
CheckEmptyInStructures(VOID)
{
    static const BYTE UsageData[] = { 0x30, 0x02, 0x06, 0x00 };
    static const BYTE ExtensionData[] = { 0x30, 0x06, 0x30, 0x04, 0x06, 0x00, 0x04, 0x00 };
    CTL_USAGE *Usage = NULL;
    CERT_EXTENSIONS *Extensions = NULL;
    DWORD Size = 0;
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = CryptDecodeObjectEx(X509_ASN_ENCODING, X509_ENHANCED_KEY_USAGE, UsageData, sizeof(UsageData), CRYPT_DECODE_ALLOC_FLAG, NULL,
                                 &Usage, &Size);
    ok(Result, "usage list: decoding failed with 0x%lx\n", GetLastError());
    if (Result)
    {
        ok(Usage->cUsageIdentifier == 1, "%lu usages\n", Usage->cUsageIdentifier);
        ok(Usage->rgpszUsageIdentifier[0] && !*Usage->rgpszUsageIdentifier[0], "usage is %s\n",
           Usage->rgpszUsageIdentifier[0] ? Usage->rgpszUsageIdentifier[0] : "missing");
        LocalFree(Usage);
    }

    SetLastError(0xdeadbeef);
    Result = CryptDecodeObjectEx(X509_ASN_ENCODING, X509_EXTENSIONS, ExtensionData, sizeof(ExtensionData), CRYPT_DECODE_ALLOC_FLAG, NULL,
                                 &Extensions, &Size);
    ok(Result, "extension list: decoding failed with 0x%lx\n", GetLastError());
    if (Result)
    {
        ok(Extensions->cExtension == 1, "%lu extensions\n", Extensions->cExtension);
        ok(Extensions->rgExtension[0].pszObjId && !*Extensions->rgExtension[0].pszObjId, "extension is %s\n",
           Extensions->rgExtension[0].pszObjId ? Extensions->rgExtension[0].pszObjId : "missing");
        LocalFree(Extensions);
    }
}

static
const char *
BytesText(const BYTE *Data, DWORD Size, char *Text)
{
    DWORD i;

    Text[0] = 0;
    for (i = 0; i < Size && i < 24; i++)
        sprintf(Text + 3 * i, "%02x ", Data[i]);
    return Text;
}

static
VOID
CheckEncoding(VOID)
{
    static const struct
    {
        const char *Text;
        BYTE Data[24];
        DWORD Size;
        DWORD Error;
    } Cases[] =
    {
        { "", { 0 }, 0, E_INVALIDARG },
        { "1", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { ".1", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.2.", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1..2", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.2..3", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.2.3.", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.2.3..", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "a", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.a", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { " 1.2", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.-2", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.+2", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1. 2", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1a.2", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1 .2", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "01.02.03", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "10.2", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "0.40", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.40", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "3.1", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "2.-1", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.2.a.4", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.2.-3.4", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.2.+3.4", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.2. 3.4", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.2.a.b", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.2.3a.4", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.2.3 .4", { 0 }, 0, CRYPT_E_ASN1_BADARGS },
        { "1.02.03", { 0x06, 0x02, 0x2a, 0x03 }, 4 },
        { "1.2a", { 0x06, 0x01, 0x2a }, 3 },
        { "1.2 ", { 0x06, 0x01, 0x2a }, 3 },
        { "1.2a.3", { 0x06, 0x02, 0x2a, 0x03 }, 4 },
        { "1.2 .3", { 0x06, 0x02, 0x2a, 0x03 }, 4 },
        { "1.2.3a", { 0x06, 0x02, 0x2a, 0x03 }, 4 },
        { "1.2.a", { 0x06, 0x02, 0x2a, 0x00 }, 4 },
        { "1.2.3.a", { 0x06, 0x03, 0x2a, 0x03, 0x00 }, 5 },
        { "1.2.-", { 0x06, 0x02, 0x2a, 0x00 }, 4 },
        { "1.2. 3", { 0x06, 0x02, 0x2a, 0x03 }, 4 },
        { "1.2.+3", { 0x06, 0x02, 0x2a, 0x03 }, 4 },
        { "1.2.-3", { 0x06, 0x0b, 0x2a, 0x81, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7d }, 13 },
        { "1.2.9223372036854775807", { 0x06, 0x0a, 0x2a, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f }, 12 },
        { "1.2.9223372036854775808", { 0x06, 0x0a, 0x2a, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f }, 12 },
        { "1.2.18446744073709551614", { 0x06, 0x0a, 0x2a, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f }, 12 },
        { "1.2.18446744073709551615", { 0x06, 0x0b, 0x2a, 0x81, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f }, 13 },
        { "1.2.18446744073709551616", { 0x06, 0x0a, 0x2a, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f }, 12 },
        { "1.2.9223372036854775807.1", { 0x06, 0x0b, 0x2a, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f, 0x01 }, 13 },
        { "1.2.9223372036854775808.1", { 0x06, 0x0b, 0x2a, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f, 0x01 }, 13 },
        { "1.2.18446744073709551615.1", { 0x06, 0x0b, 0x2a, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f, 0x01 }, 13 },
        { "1.2.-18446744073709551616", { 0x06, 0x0b, 0x2a, 0x81, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x00 }, 13 },
        { "2.9223372036854775807", { 0x06, 0x0a, 0x81, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x4f }, 12 },
        { "2.9223372036854775808", { 0x06, 0x0a, 0x81, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x4f }, 12 },
        { "2.18446744073709551535", { 0x06, 0x0a, 0x81, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x4f }, 12 },
        { "2.18446744073709551615", { 0x06, 0x0a, 0x81, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x4f }, 12 },
        { "2.18446744073709551616", { 0x06, 0x0a, 0x81, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x4f }, 12 },
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        CTL_USAGE Usage = { 1, (LPSTR *)&Cases[i].Text };
        char Text[24 * 3 + 1];
        BYTE *Encoded = NULL;
        DWORD Size = 0, Error;
        BOOL Result;

        SetLastError(0xdeadbeef);
        Result = CryptEncodeObjectEx(X509_ASN_ENCODING, X509_OBJECT_IDENTIFIER, &Cases[i].Text, CRYPT_ENCODE_ALLOC_FLAG, NULL, &Encoded, &Size);
        Error = Result ? 0 : GetLastError();
        ok(Error == Cases[i].Error, "\"%s\": encoding gave 0x%lx, expected 0x%lx\n", Cases[i].Text, Error, Cases[i].Error);
        if (Result)
        {
            ok(Size == Cases[i].Size && !memcmp(Encoded, Cases[i].Data, Size), "\"%s\": encoded as %s\n",
               Cases[i].Text, BytesText(Encoded, Size, Text));
            LocalFree(Encoded);
        }

        SetLastError(0xdeadbeef);
        Encoded = NULL;
        Result = CryptEncodeObjectEx(X509_ASN_ENCODING, X509_ENHANCED_KEY_USAGE, &Usage, CRYPT_ENCODE_ALLOC_FLAG, NULL, &Encoded, &Size);
        Error = Result ? 0 : GetLastError();
        ok(Error == Cases[i].Error, "\"%s\" in a list: encoding gave 0x%lx, expected 0x%lx\n", Cases[i].Text, Error, Cases[i].Error);
        if (Result)
        {
            ok(Size == 2 + Cases[i].Size && !memcmp(Encoded + 2, Cases[i].Data, Cases[i].Size), "\"%s\" in a list: %lu bytes encoded\n",
               Cases[i].Text, Size);
            LocalFree(Encoded);
        }
    }
}

START_TEST(ObjectIdentifier)
{
    CheckDecoding();
    CheckEmptyInStructures();
    CheckEncoding();
}
