/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the searches of CertFindCertificateInStore
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <wincrypt.h>

#define CERTIFICATES 8

static HCERTSTORE Store;
static PCCERT_CONTEXT Certificates[CERTIFICATES];

static const struct
{
    const char *Name;
    const char *Usages[3];
    const char *Property[3];
    const char *Extension;
} Definitions[CERTIFICATES] =
{
    { "CN=Alpha, O=Contoso", { szOID_PKIX_KP_CLIENT_AUTH, szOID_PKIX_KP_SERVER_AUTH } },
    { "CN=Beta, O=Contoso", { szOID_PKIX_KP_CODE_SIGNING } },
    { "CN=Gamma, O=contoso" },
    { "CN=Delta, O=Fabrikam", { NULL }, { szOID_PKIX_KP_SERVER_AUTH } },
    { "CN=Epsilon, OU=Contoso", { szOID_PKIX_KP_CLIENT_AUTH, szOID_PKIX_KP_SERVER_AUTH }, { szOID_PKIX_KP_SERVER_AUTH } },
    { "CN=Zeta, O=Contoso Ltd", { szOID_PKIX_KP_SERVER_AUTH }, { szOID_PKIX_KP_CLIENT_AUTH } },
    { "CN=Eta", { NULL }, { NULL }, szOID_CROSS_CERT_DIST_POINTS },
    { "CN=Theta", { NULL }, { NULL }, szOID_SUBJECT_INFO_ACCESS }
};

static CERT_ENHKEY_USAGE
MakeUsage(const char *const *Identifiers)
{
    CERT_ENHKEY_USAGE Usage = { 0, (LPSTR *)Identifiers };

    while (Usage.cUsageIdentifier < 3 && Identifiers[Usage.cUsageIdentifier])
        Usage.cUsageIdentifier++;
    return Usage;
}

static PCCERT_CONTEXT
MakeCertificate(ULONG Index)
{
    static BYTE Null[] = { 5, 0 }, Signature[] = { 1, 2, 3, 4 }, Empty[] = { 0x30, 0 };
    BYTE Name[256], Usage[256], Info[1024], Encoded[2048], Key[] = { 0x30, 6, 2, 1, 5, 2, 1, 3 };
    CERT_ENHKEY_USAGE Usages = MakeUsage(Definitions[Index].Usages), Property = MakeUsage(Definitions[Index].Property);
    DWORD Size = sizeof(Name), UsageSize = sizeof(Usage), InfoSize = sizeof(Info), EncodedSize = sizeof(Encoded);
    CERT_SIGNED_CONTENT_INFO Signed = { { 0 } };
    CERT_INFO Certificate = { CERT_V3 };
    PCCERT_CONTEXT Context = NULL;
    CERT_EXTENSION Extension;
    BYTE Serial = Index + 1;

    Key[4] += Index;
    ok(CertStrToNameA(X509_ASN_ENCODING, Definitions[Index].Name, CERT_X500_NAME_STR, NULL, Name, &Size, NULL),
       "%lu: error %lu\n", Index, GetLastError());
    Certificate.SerialNumber.cbData = 1;
    Certificate.SerialNumber.pbData = &Serial;
    Certificate.SignatureAlgorithm.pszObjId = szOID_RSA_SHA256RSA;
    Certificate.SignatureAlgorithm.Parameters.cbData = sizeof(Null);
    Certificate.SignatureAlgorithm.Parameters.pbData = Null;
    Certificate.Issuer.cbData = Size;
    Certificate.Issuer.pbData = Name;
    Certificate.Subject = Certificate.Issuer;
    Certificate.NotBefore.dwHighDateTime = 0x01d90000;
    Certificate.NotAfter.dwHighDateTime = 0x01e90000;
    Certificate.SubjectPublicKeyInfo.Algorithm.pszObjId = szOID_RSA_RSA;
    Certificate.SubjectPublicKeyInfo.Algorithm.Parameters = Certificate.SignatureAlgorithm.Parameters;
    Certificate.SubjectPublicKeyInfo.PublicKey.cbData = sizeof(Key);
    Certificate.SubjectPublicKeyInfo.PublicKey.pbData = Key;
    if (Usages.cUsageIdentifier)
    {
        ok(CryptEncodeObject(X509_ASN_ENCODING, X509_ENHANCED_KEY_USAGE, &Usages, Usage, &UsageSize),
           "%lu: error %lu\n", Index, GetLastError());
        Extension.pszObjId = szOID_ENHANCED_KEY_USAGE;
        Extension.Value.cbData = UsageSize;
        Extension.Value.pbData = Usage;
    }
    else
    {
        Extension.pszObjId = (LPSTR)Definitions[Index].Extension;
        Extension.Value.cbData = sizeof(Empty);
        Extension.Value.pbData = Empty;
    }
    Extension.fCritical = FALSE;
    Certificate.cExtension = Extension.pszObjId != NULL;
    Certificate.rgExtension = &Extension;
    ok(CryptEncodeObject(X509_ASN_ENCODING, X509_CERT_TO_BE_SIGNED, &Certificate, Info, &InfoSize),
       "%lu: error %lu\n", Index, GetLastError());
    Signed.ToBeSigned.cbData = InfoSize;
    Signed.ToBeSigned.pbData = Info;
    Signed.SignatureAlgorithm = Certificate.SignatureAlgorithm;
    Signed.Signature.cbData = sizeof(Signature);
    Signed.Signature.pbData = Signature;
    ok(CryptEncodeObject(X509_ASN_ENCODING, X509_CERT, &Signed, Encoded, &EncodedSize),
       "%lu: error %lu\n", Index, GetLastError());
    ok(CertAddEncodedCertificateToStore(Store, X509_ASN_ENCODING, Encoded, EncodedSize, CERT_STORE_ADD_ALWAYS, &Context),
       "%lu: error %lu\n", Index, GetLastError());
    if (Context && Property.cUsageIdentifier)
        ok(CertSetEnhancedKeyUsage(Context, &Property), "%lu: error %lu\n", Index, GetLastError());
    return Context;
}

static ULONG
Find(DWORD Encoding, DWORD Flags, DWORD Type, const void *Parameter, DWORD *Error)
{
    PCCERT_CONTEXT Context = NULL;
    ULONG Found = 0, Index;

    SetLastError(0xdeadbeef);
    while ((Context = CertFindCertificateInStore(Store, Encoding, Flags, Type, Parameter, Context)))
    {
        for (Index = 0; Index < CERTIFICATES; Index++)
        {
            if (CertCompareCertificate(X509_ASN_ENCODING, Context->pCertInfo, Certificates[Index]->pCertInfo))
                Found |= 1 << Index;
        }
        SetLastError(0xdeadbeef);
    }
    *Error = GetLastError();
    return Found;
}

#define CheckFind(Encoding, Flags, Type, Parameter, Expected) \
    CheckFindLine(__LINE__, Encoding, Flags, Type, Parameter, Expected)

static void
CheckFindLine(ULONG Line, DWORD Encoding, DWORD Flags, DWORD Type, const void *Parameter, ULONG Expected)
{
    DWORD Error;
    ULONG Found = Find(Encoding, Flags, Type, Parameter, &Error);

    ok(Found == Expected, "line %lu, flags 0x%lx: found 0x%02lx, expected 0x%02lx\n", Line, Flags, Found, Expected);
    ok(Error == (DWORD)CRYPT_E_NOT_FOUND, "line %lu, flags 0x%lx: error 0x%lx\n", Line, Flags, Error);
}

static void
SetProperties(void)
{
    CRYPT_KEY_PROV_INFO Key = { L"LiberNT", L"Provider", PROV_RSA_FULL, 0, 0, NULL, AT_SIGNATURE };
    CRYPT_DATA_BLOB Empty = { 2, (BYTE *)"\x30" }, Name = { sizeof(L"name"), (BYTE *)L"name" };
    DWORD KeySpec = AT_KEYEXCHANGE;

    ok(CertSetCertificateContextProperty(Certificates[0], CERT_KEY_PROV_INFO_PROP_ID, 0, &Key),
       "error %lu\n", GetLastError());
    Key.dwKeySpec = AT_KEYEXCHANGE;
    ok(CertSetCertificateContextProperty(Certificates[2], CERT_KEY_PROV_INFO_PROP_ID, 0, &Key),
       "error %lu\n", GetLastError());
    ok(CertSetCertificateContextProperty(Certificates[3], CERT_KEY_SPEC_PROP_ID, 0, &KeySpec),
       "error %lu\n", GetLastError());
    ok(CertSetCertificateContextProperty(Certificates[1], CERT_CROSS_CERT_DIST_POINTS_PROP_ID, 0, &Empty),
       "error %lu\n", GetLastError());
    ok(CertSetCertificateContextProperty(Certificates[4], CERT_SUBJECT_INFO_ACCESS_PROP_ID, 0, &Empty),
       "error %lu\n", GetLastError());
    ok(CertSetCertificateContextProperty(Certificates[5], CERT_FRIENDLY_NAME_PROP_ID, 0, &Name),
       "error %lu\n", GetLastError());
}

static void
Test_Usage(void)
{
    static const char *const Identifiers[][3] =
    {
        { NULL },
        { szOID_PKIX_KP_CLIENT_AUTH },
        { szOID_PKIX_KP_SERVER_AUTH },
        { szOID_PKIX_KP_CLIENT_AUTH, szOID_PKIX_KP_SERVER_AUTH },
        { szOID_PKIX_KP_CLIENT_AUTH, szOID_PKIX_KP_CODE_SIGNING },
        { "1.2.3" }
    };
    static const BYTE Expected[64][ARRAYSIZE(Identifiers) + 1] =
    {
        { 0x3b, 0x3b, 0x31, 0x39, 0x31, 0x00, 0x00 },
        { 0xff, 0xff, 0xf5, 0xfd, 0xf5, 0xc4, 0xc4 },
        { 0x33, 0x33, 0x11, 0x31, 0x11, 0x00, 0x00 },
        { 0xff, 0xff, 0xdd, 0xfd, 0xdd, 0xcc, 0xcc },
        { 0x38, 0x38, 0x20, 0x18, 0x00, 0x00, 0x00 },
        { 0xff, 0xff, 0xe7, 0xdf, 0xc7, 0xc7, 0xc7 },
        { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff },
        { 0xc4, 0xc4, 0xc4, 0xc4, 0xc4, 0xc4, 0xc4 },
        { 0xc4, 0xc4, 0xc4, 0xc4, 0xc4, 0xc4, 0xc4 },
        { 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc },
        { 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc },
        { 0xc7, 0xc7, 0xc7, 0xc7, 0xc7, 0xc7, 0xc7 },
        { 0xc7, 0xc7, 0xc7, 0xc7, 0xc7, 0xc7, 0xc7 },
        { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff },
        { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff },
        { 0x3b, 0x3b, 0x31, 0x39, 0x39, 0x33, 0x00 },
        { 0xff, 0xff, 0xf5, 0xfd, 0xfd, 0xf7, 0xc4 },
        { 0x33, 0x33, 0x11, 0x31, 0x31, 0x13, 0x00 },
        { 0xff, 0xff, 0xdd, 0xfd, 0xfd, 0xdf, 0xcc },
        { 0x38, 0x38, 0x20, 0x18, 0x38, 0x20, 0x00 },
        { 0xff, 0xff, 0xe7, 0xdf, 0xff, 0xe7, 0xc7 },
        { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff },
        { 0xc4, 0xc4, 0xc4, 0xc4, 0xc4, 0xc4, 0xc4 },
        { 0xc4, 0xc4, 0xc4, 0xc4, 0xc4, 0xc4, 0xc4 },
        { 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc },
        { 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc },
        { 0xc7, 0xc7, 0xc7, 0xc7, 0xc7, 0xc7, 0xc7 },
        { 0xc7, 0xc7, 0xc7, 0xc7, 0xc7, 0xc7, 0xc7 },
        { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff },
        { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff },
        { 0x00, 0xff, 0xc5, 0xdd, 0xc5, 0xc4, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xc5, 0xc4, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xc5, 0xc4, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xc5, 0xc4, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xc5, 0xc4, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xc5, 0xc4, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xc5, 0xc4, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xc5, 0xc4, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xc5, 0xc4, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xc5, 0xc4, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xc5, 0xc4, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xc5, 0xc4, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xc5, 0xc4, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xc5, 0xc4, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xc5, 0xc4, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xc5, 0xc4, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xdd, 0xc7, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xdd, 0xc7, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xdd, 0xc7, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xdd, 0xc7, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xdd, 0xc7, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xdd, 0xc7, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xdd, 0xc7, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xdd, 0xc7, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xdd, 0xc7, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xdd, 0xc7, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xdd, 0xc7, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xdd, 0xc7, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xdd, 0xc7, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xdd, 0xc7, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xdd, 0xc7, 0xc4 },
        { 0x00, 0xff, 0xc5, 0xdd, 0xdd, 0xc7, 0xc4 }
    };
    ULONG Flags, Index;

    for (Flags = 0; Flags < ARRAYSIZE(Expected); Flags++)
    {
        if (!(Flags & CERT_FIND_VALID_ENHKEY_USAGE_FLAG))
            CheckFind(X509_ASN_ENCODING, Flags, CERT_FIND_ENHKEY_USAGE, NULL, Expected[Flags][0]);
        for (Index = 0; Index < ARRAYSIZE(Identifiers); Index++)
        {
            CERT_ENHKEY_USAGE Usage = MakeUsage(Identifiers[Index]);

            CheckFind(X509_ASN_ENCODING, Flags, CERT_FIND_ENHKEY_USAGE, &Usage, Expected[Flags][Index + 1]);
        }
    }
}

static void
Test_Property(void)
{
    static const struct
    {
        DWORD Property;
        ULONG Expected;
    } Tests[] =
    {
        { CERT_KEY_PROV_INFO_PROP_ID, 0x05 },
        { CERT_FRIENDLY_NAME_PROP_ID, 0x20 },
        { CERT_ENHKEY_USAGE_PROP_ID, 0x38 },
        { CERT_SHA1_HASH_PROP_ID, 0xff },
        { CERT_MD5_HASH_PROP_ID, 0xff },
        { CERT_SHA256_HASH_PROP_ID, 0xff },
        { CERT_KEY_IDENTIFIER_PROP_ID, 0xff },
        { CERT_ACCESS_STATE_PROP_ID, 0xff },
        { CERT_KEY_SPEC_PROP_ID, 0x0d },
        { CERT_KEY_CONTEXT_PROP_ID, 0x08 },
        { 0, 0 },
        { 0x12345, 0 }
    };
    static const ULONG KeySpecs[] = { 0, 0x0c, 0x01, 0 };
    DWORD Index;

    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        DWORD Error;
        ULONG Found = Find(X509_ASN_ENCODING, 0, CERT_FIND_PROPERTY, &Tests[Index].Property, &Error);

        ok(Found == Tests[Index].Expected, "property %lu: found 0x%02lx, expected 0x%02lx\n", Tests[Index].Property,
           Found, Tests[Index].Expected);
        ok(Error == (DWORD)CRYPT_E_NOT_FOUND, "property %lu: error 0x%lx\n", Tests[Index].Property, Error);
    }
    for (Index = 0; Index < ARRAYSIZE(KeySpecs); Index++)
        CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_KEY_SPEC, &Index, KeySpecs[Index]);
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_HAS_PRIVATE_KEY, NULL, 0x0d);
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_CROSS_CERT_DIST_POINTS, NULL, 0x42);
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_SUBJECT_INFO_ACCESS, NULL, 0x90);
}

static void
FormatHash(const BYTE *Hash, ULONG Length, const WCHAR *Format, WCHAR *Text, SIZE_T TextLength)
{
    SIZE_T Used = 0;
    ULONG Index;

    for (Index = 0; Index < Length; Index++)
        Used += swprintf(Text + Used, TextLength - Used, Format, Hash[Index]);
}

static void
Test_HashText(void)
{
    WCHAR Text[128];
    DWORD Size = 20;
    BYTE Hash[21];

    ok(CertGetCertificateContextProperty(Certificates[3], CERT_SHA1_HASH_PROP_ID, Hash, &Size),
       "error %lu\n", GetLastError());
    Hash[20] = 0;
    FormatHash(Hash, 20, L"%02X", Text, ARRAYSIZE(Text));
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_HASH_STR, Text, 0x08);
    CheckFind(0, 0, CERT_FIND_HASH_STR, Text, 0x08);
    wcscat(Text, L"\r\n");
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_HASH_STR, Text, 0x08);
    FormatHash(Hash, 20, L"%02x", Text, ARRAYSIZE(Text));
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_HASH_STR, Text, 0x08);
    Text[38] = 0;
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_HASH_STR, Text, 0);
    Text[37] = 0;
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_HASH_STR, Text, 0);
    FormatHash(Hash, 21, L"%02x", Text, ARRAYSIZE(Text));
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_HASH_STR, Text, 0);
    FormatHash(Hash, 20, L"%02x ", Text, ARRAYSIZE(Text));
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_HASH_STR, Text, 0x08);
    Text[0] = 0x200e;
    FormatHash(Hash, 20, L"%02x", Text + 1, ARRAYSIZE(Text) - 1);
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_HASH_STR, Text, 0);
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_HASH_STR, L"", 0);
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_HASH_STR, L"zz", 0);
}

static void
Test_Hash(void)
{
    CRYPT_HASH_BLOB Blob;
    BYTE Hash[52];
    DWORD Size;

    Blob.pbData = Hash;
    Size = 20;
    ok(CertGetCertificateContextProperty(Certificates[4], CERT_SHA1_HASH_PROP_ID, Hash, &Size),
       "error %lu\n", GetLastError());
    Size = 32;
    ok(CertGetCertificateContextProperty(Certificates[4], CERT_SHA256_HASH_PROP_ID, Hash + 20, &Size),
       "error %lu\n", GetLastError());
    Blob.cbData = 20;
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_SHA1_HASH, &Blob, 0x10);
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_SHA1_SHA256_HASH, &Blob, 0);
    Blob.cbData = 52;
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_SHA1_SHA256_HASH, &Blob, 0x10);
    Hash[51] ^= 1;
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_SHA1_SHA256_HASH, &Blob, 0);
    Hash[51] ^= 1;
    Hash[0] ^= 1;
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_SHA1_SHA256_HASH, &Blob, 0);
    Blob.pbData = Hash + 20;
    Blob.cbData = 32;
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_SHA256_HASH, &Blob, 0x10);
    Blob.cbData = 31;
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_SHA256_HASH, &Blob, 0);

    Size = 16;
    ok(CertGetCertificateContextProperty(Certificates[5], CERT_SUBJECT_PUBLIC_KEY_MD5_HASH_PROP_ID, Hash, &Size),
       "error %lu\n", GetLastError());
    Blob.pbData = Hash;
    Blob.cbData = 16;
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_PUBKEY_MD5_HASH, &Blob, 0x20);
    Blob.cbData = 15;
    CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_PUBKEY_MD5_HASH, &Blob, 0);
}

#define ATTRIBUTE(Identifier, Type, Text) { Identifier, Type, { sizeof(Text) - sizeof(Text[0]), (BYTE *)Text } }
#define ORGANIZATION(Type, Text) { ATTRIBUTE(szOID_ORGANIZATION_NAME, Type, Text) }, 1

static void
Test_Attributes(void)
{
    static const struct
    {
        CERT_RDN_ATTR Attributes[2];
        ULONG Count;
        DWORD Flags;
        ULONG Expected;
    } Tests[] =
    {
        { ORGANIZATION(CERT_RDN_PRINTABLE_STRING, "Contoso"), 0, 0x03 },
        { ORGANIZATION(CERT_RDN_ANY_TYPE, "Contoso"), 0, 0x03 },
        { ORGANIZATION(CERT_RDN_UTF8_STRING, "Contoso"), 0, 0 },
        { ORGANIZATION(CERT_RDN_ANY_TYPE, "CONTOSO"), 0, 0 },
        { ORGANIZATION(CERT_RDN_ANY_TYPE, "CONTOSO"), CERT_CASE_INSENSITIVE_IS_RDN_ATTRS_FLAG, 0x07 },
        { ORGANIZATION(CERT_RDN_ANY_TYPE, "Conto"), 0, 0 },
        { ORGANIZATION(CERT_RDN_ANY_TYPE, ""), 0, 0 },
        { ORGANIZATION(CERT_RDN_UNICODE_STRING, L"Contoso"), CERT_UNICODE_IS_RDN_ATTRS_FLAG, 0 },
        { ORGANIZATION(CERT_RDN_PRINTABLE_STRING, L"Contoso"), CERT_UNICODE_IS_RDN_ATTRS_FLAG, 0x03 },
        { ORGANIZATION(CERT_RDN_ANY_TYPE, L"Contoso"), CERT_UNICODE_IS_RDN_ATTRS_FLAG, 0x03 },
        { ORGANIZATION(CERT_RDN_ANY_TYPE, L"CONTOSO"),
          CERT_UNICODE_IS_RDN_ATTRS_FLAG | CERT_CASE_INSENSITIVE_IS_RDN_ATTRS_FLAG, 0x07 },
        { { { szOID_ORGANIZATION_NAME, CERT_RDN_ANY_TYPE, { 0, NULL } } }, 1, 0, 0x2f },
        { { ATTRIBUTE(NULL, CERT_RDN_ANY_TYPE, "Contoso") }, 1, 0, 0x13 },
        { { ATTRIBUTE(szOID_COMMON_NAME, 0, "Beta"), ATTRIBUTE(szOID_ORGANIZATION_NAME, 0, "Contoso") }, 2, 0, 0x02 },
        { { ATTRIBUTE(szOID_COMMON_NAME, 0, "Beta"), ATTRIBUTE(szOID_ORGANIZATION_NAME, 0, "Other") }, 2, 0, 0 },
        { { { NULL } }, 0, 0, 0xff }
    };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        CERT_RDN Name = { Tests[Index].Count, (CERT_RDN_ATTR *)Tests[Index].Attributes };
        DWORD Error;
        ULONG Found;

        Found = Find(X509_ASN_ENCODING, Tests[Index].Flags, CERT_FIND_SUBJECT_ATTR, &Name, &Error);
        ok(Found == Tests[Index].Expected, "subject %lu: found 0x%02lx, expected 0x%02lx\n", Index, Found,
           Tests[Index].Expected);
        ok(Error == (DWORD)CRYPT_E_NOT_FOUND, "subject %lu: error 0x%lx\n", Index, Error);
        Found = Find(X509_ASN_ENCODING, Tests[Index].Flags, CERT_FIND_ISSUER_ATTR, &Name, &Error);
        ok(Found == Tests[Index].Expected, "issuer %lu: found 0x%02lx, expected 0x%02lx\n", Index, Found,
           Tests[Index].Expected);
        ok(Error == (DWORD)CRYPT_E_NOT_FOUND, "issuer %lu: error 0x%lx\n", Index, Error);
        if (!Index)
            CheckFind(0, 0, CERT_FIND_SUBJECT_ATTR, &Name, 0);
    }
}

START_TEST(CertFind)
{
    BOOL Created = TRUE;
    ULONG Index;

    Store = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, CERT_STORE_CREATE_NEW_FLAG, NULL);
    ok(Store != NULL, "error %lu\n", GetLastError());
    for (Index = 0; Index < CERTIFICATES; Index++)
    {
        Certificates[Index] = MakeCertificate(Index);
        Created = Created && Certificates[Index];
    }
    if (Created)
    {
        SetProperties();
        Test_Usage();
        Test_Property();
        Test_HashText();
        Test_Hash();
        Test_Attributes();
        CheckFind(X509_ASN_ENCODING, 0, CERT_FIND_ANY, NULL, 0xff);
        CheckFind(0, 0, CERT_FIND_ANY, NULL, 0xff);
        CheckFind(X509_ASN_ENCODING, 0, 24 << CERT_COMPARE_SHIFT, NULL, 0);
        CheckFind(X509_ASN_ENCODING, 0, 99 << CERT_COMPARE_SHIFT, NULL, 0);
    }
    else
    {
        skip("The certificates were not created\n");
    }
    for (Index = 0; Index < CERTIFICATES; Index++)
        CertFreeCertificateContext(Certificates[Index]);
    CertCloseStore(Store, 0);
}
