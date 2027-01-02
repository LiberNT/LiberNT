/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     CertNameToStrW renders an attribute without an X.500 key name as OID.<oid>
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <wincrypt.h>

static void CheckName(const CERT_NAME_BLOB *Blob, DWORD StrType, PCWSTR Expected)
{
    WCHAR Text[256];
    DWORD Needed, Written;

    Needed = CertNameToStrW(X509_ASN_ENCODING, (PCERT_NAME_BLOB)Blob, StrType, NULL, 0);
    ok(Needed == wcslen(Expected) + 1, "type 0x%lx: %lu characters needed, expected %Iu\n", StrType, Needed,
       wcslen(Expected) + 1);
    Written = CertNameToStrW(X509_ASN_ENCODING, (PCERT_NAME_BLOB)Blob, StrType, Text, ARRAYSIZE(Text));
    ok(Written == Needed, "type 0x%lx: %lu characters written, %lu needed\n", StrType, Written, Needed);
    ok(wcscmp(Text, Expected) == 0, "type 0x%lx: got \"%ls\", expected \"%ls\"\n", StrType, Text, Expected);
}

static void CheckUniversalStrings(void)
{
    static const struct
    {
        BYTE Encoded[14];
        PCWSTR Expected;
    } Cases[] =
    {
        { { 0x1c, 12, 0, 0, 0, 'A', 0, 0, 0, 'B', 0, 0, 0, 'C' }, L"ABC" },
        { { 0x1c, 4, 0, 1, 0, 0 }, L"\xd800\xdc00" },
        { { 0x1c, 12, 0, 0, 0, 'A', 0, 1, 0xf6, 0, 0, 0, 0, 'B' }, L"A\xd83d\xde00" L"B" },
        { { 0x1c, 4, 0, 0x10, 0xff, 0xff }, L"\xdbff\xdfff" },
        { { 0x1c, 4, 0, 0x11, 0, 0 }, L"\xfffd" },
        { { 0x1c, 6, 0, 0, 0, 'A', 0, 'B' }, L"A" },
        { { 0x1c, 2, 0, 'A' }, L"" },
    };
    CERT_NAME_VALUE *Value;
    DWORD Size, i;
    BOOL Ret;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Value = NULL;
        Ret = CryptDecodeObjectEx(X509_ASN_ENCODING, X509_UNICODE_NAME_VALUE, Cases[i].Encoded,
                                  Cases[i].Encoded[1] + 2, CRYPT_DECODE_ALLOC_FLAG, NULL, &Value, &Size);
        ok(Ret, "%lu: CryptDecodeObjectEx failed with %lu\n", i, GetLastError());
        if (!Ret)
            continue;
        ok(Value->dwValueType == CERT_RDN_UNIVERSAL_STRING, "%lu: type %lu\n", i, Value->dwValueType);
        ok(Value->Value.cbData == wcslen(Cases[i].Expected) * sizeof(WCHAR), "%lu: %lu bytes\n", i,
           Value->Value.cbData);
        ok(!wcscmp((const WCHAR *)Value->Value.pbData, Cases[i].Expected), "%lu: got %s\n", i,
           wine_dbgstr_w((const WCHAR *)Value->Value.pbData));
        LocalFree(Value);
    }
}

START_TEST(NameToStr)
{
    CERT_RDN_ATTR OrgUnit = { (LPSTR)szOID_ORGANIZATIONAL_UNIT_NAME, CERT_RDN_PRINTABLE_STRING,
                              { 9, (BYTE *)"Microsoft" } };
    CERT_RDN_ATTR Person[2] = {
        { (LPSTR)szOID_COMMON_NAME, CERT_RDN_PRINTABLE_STRING, { 8, (BYTE *)"Joe Cool" } },
        { (LPSTR)szOID_TITLE, CERT_RDN_PRINTABLE_STRING, { 10, (BYTE *)"Programmer" } },
    };
    CERT_RDN_ATTR Unknown = { (LPSTR)"1.2.3.4.5.6", CERT_RDN_PRINTABLE_STRING, { 7, (BYTE *)"Unknown" } };
    CERT_RDN Rdns[3] = { { 1, &OrgUnit }, { 2, Person }, { 1, &Unknown } };
    CERT_NAME_INFO Info = { 3, Rdns };
    CERT_NAME_BLOB Blob = { 0, NULL };
    BOOL Ret;

    CheckUniversalStrings();
    Ret = CryptEncodeObjectEx(X509_ASN_ENCODING, X509_NAME, &Info, CRYPT_ENCODE_ALLOC_FLAG, NULL, &Blob.pbData,
                              &Blob.cbData);
    ok(Ret, "CryptEncodeObjectEx failed with %lu\n", GetLastError());
    if (!Ret)
        return;

    CheckName(&Blob, CERT_X500_NAME_STR, L"OU=Microsoft, CN=Joe Cool + T=Programmer, OID.1.2.3.4.5.6=Unknown");
    CheckName(&Blob, CERT_X500_NAME_STR | CERT_NAME_STR_REVERSE_FLAG,
              L"OID.1.2.3.4.5.6=Unknown, CN=Joe Cool + T=Programmer, OU=Microsoft");
    CheckName(&Blob, CERT_OID_NAME_STR, L"2.5.4.11=Microsoft, 2.5.4.3=Joe Cool + 2.5.4.12=Programmer, 1.2.3.4.5.6=Unknown");
    CheckName(&Blob, CERT_SIMPLE_NAME_STR, L"Microsoft, Joe Cool + Programmer, Unknown");

    LocalFree(Blob.pbData);
}
