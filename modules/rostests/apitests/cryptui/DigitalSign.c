/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test signing files with CryptUIWizDigitalSign
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <ncrypt.h>
#include <cryptuiapi.h>

#define OPUS_NONE { 0x30, 0x00 }
#define OPUS_EMPTY { 0x30, 0x08, 0xa0, 0x02, 0x80, 0x00, 0xa1, 0x02, 0x80, 0x00 }

static const WCHAR ContainerName[] = L"LntDigitalSign";

typedef struct _SIGN_REQUEST
{
    PCCERT_CONTEXT Certificate;
    const char *Hash;
    const WCHAR *Description;
    const WCHAR *Url;
    DWORD Additional;
    DWORD Flags;
} SIGN_REQUEST;

typedef struct _SIGN_EXPECTATION
{
    const char *Hash;
    BYTE Opus[32];
    DWORD OpusSize;
    BOOL PageHashes;
} SIGN_EXPECTATION;

typedef struct _TEST_FILE
{
    WCHAR Path[MAX_PATH];
} TEST_FILE;

static void
CreateFileCopy(TEST_FILE *File)
{
    WCHAR Self[MAX_PATH], Directory[MAX_PATH];

    GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self));
    GetTempPathW(ARRAYSIZE(Directory), Directory);
    GetTempFileNameW(Directory, L"sgn", 0, File->Path);
    ok(CopyFileW(Self, File->Path, FALSE), "CopyFileW failed, error %lu\n", GetLastError());
}

static PCCERT_CONTEXT
CreateCertificate(HCRYPTPROV_OR_NCRYPT_KEY_HANDLE Key, const WCHAR *Provider, DWORD Type, DWORD KeySpec)
{
    static LPSTR Purpose = szOID_PKIX_KP_CODE_SIGNING;
    CRYPT_ALGORITHM_IDENTIFIER Algorithm = { szOID_RSA_SHA256RSA };
    CRYPT_KEY_PROV_INFO Info = { (WCHAR *)ContainerName, (WCHAR *)Provider, Type, 0, 0, NULL, KeySpec };
    CERT_ENHKEY_USAGE Usage = { 1, &Purpose };
    CERT_EXTENSION Extension = { szOID_ENHANCED_KEY_USAGE };
    CERT_EXTENSIONS Extensions = { 1, &Extension };
    BYTE NameData[64];
    CERT_NAME_BLOB Name = { sizeof(NameData), NameData };
    PCCERT_CONTEXT Certificate;

    ok(CertStrToNameW(X509_ASN_ENCODING, L"CN=LntDigitalSign", CERT_X500_NAME_STR, NULL, NameData, &Name.cbData, NULL),
       "CertStrToNameW failed, error 0x%lx\n", GetLastError());
    ok(CryptEncodeObjectEx(X509_ASN_ENCODING, X509_ENHANCED_KEY_USAGE, &Usage, CRYPT_ENCODE_ALLOC_FLAG, NULL,
                           &Extension.Value.pbData, &Extension.Value.cbData),
       "CryptEncodeObjectEx failed, error 0x%lx\n", GetLastError());
    Certificate = CertCreateSelfSignCertificate(Key, &Name, 0, &Info, &Algorithm, NULL, NULL, &Extensions);
    ok(Certificate != NULL, "CertCreateSelfSignCertificate failed, error 0x%lx\n", GetLastError());
    LocalFree(Extension.Value.pbData);
    return Certificate;
}

static const CRYPT_DATA_BLOB *
FindAttribute(const char *Name, const CRYPT_ATTRIBUTES *Attributes, const char *Identifier)
{
    ULONG i;

    for (i = 0; i < Attributes->cAttr; i++)
    {
        if (!strcmp(Attributes->rgAttr[i].pszObjId, Identifier) && Attributes->rgAttr[i].cValue == 1)
            return Attributes->rgAttr[i].rgValue;
    }
    ok(FALSE, "%s: no attribute %s\n", Name, Identifier);
    return NULL;
}

static void
CheckAttribute(const char *Name, const CRYPT_ATTRIBUTES *Attributes, const char *Identifier, const BYTE *Expected,
               DWORD Size)
{
    const CRYPT_DATA_BLOB *Value = FindAttribute(Name, Attributes, Identifier);

    if (!Value)
        return;
    ok(Value->cbData == Size, "%s: attribute %s has %lu bytes, expected %lu\n", Name, Identifier, Value->cbData, Size);
    ok(Value->cbData == Size && !memcmp(Value->pbData, Expected, Size), "%s: wrong attribute %s\n", Name, Identifier);
}

static void
CheckSigner(const char *Name, HCRYPTMSG Message, const SIGN_EXPECTATION *Expected)
{
    static const BYTE ContentType[] = { 0x06, 0x0a, 0x2b, 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x02, 0x01, 0x04 };
    static const BYTE Statement[] = { 0x30, 0x0c, 0x06, 0x0a, 0x2b, 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x02, 0x01, 0x15 };
    CMSG_SIGNER_INFO *Signer;
    DWORD Size = 0;

    ok(CryptMsgGetParam(Message, CMSG_SIGNER_INFO_PARAM, 0, NULL, &Size), "%s: no signer, error 0x%lx\n", Name,
       GetLastError());
    Signer = calloc(1, Size + 1);
    if (CryptMsgGetParam(Message, CMSG_SIGNER_INFO_PARAM, 0, Signer, &Size))
    {
        ok(!strcmp(Signer->HashAlgorithm.pszObjId, Expected->Hash), "%s: hash %s, expected %s\n", Name,
           Signer->HashAlgorithm.pszObjId, Expected->Hash);
        ok(!strcmp(Signer->HashEncryptionAlgorithm.pszObjId, szOID_RSA_RSA), "%s: algorithm %s\n", Name,
           Signer->HashEncryptionAlgorithm.pszObjId);
        ok(Signer->EncryptedHash.cbData == 256, "%s: signature of %lu bytes\n", Name, Signer->EncryptedHash.cbData);
        ok(Signer->UnauthAttrs.cAttr == 0, "%s: %lu unauthenticated attributes\n", Name, Signer->UnauthAttrs.cAttr);
        ok(Signer->AuthAttrs.cAttr == 4, "%s: %lu authenticated attributes\n", Name, Signer->AuthAttrs.cAttr);
        CheckAttribute(Name, &Signer->AuthAttrs, SPC_SP_OPUS_INFO_OBJID, Expected->Opus, Expected->OpusSize);
        CheckAttribute(Name, &Signer->AuthAttrs, SPC_STATEMENT_TYPE_OBJID, Statement, sizeof(Statement));
        CheckAttribute(Name, &Signer->AuthAttrs, szOID_RSA_contentType, ContentType, sizeof(ContentType));
        FindAttribute(Name, &Signer->AuthAttrs, szOID_RSA_messageDigest);
    }
    free(Signer);
}

static void
CheckSignature(const char *Name, const WCHAR *Path, PCCERT_CONTEXT Certificate, const SIGN_EXPECTATION *Expected)
{
    DWORD Count = 0, Size = sizeof(Count);
    HCERTSTORE Store = NULL;
    HCRYPTMSG Message = NULL;

    if (!CryptQueryObject(CERT_QUERY_OBJECT_FILE, Path, CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED,
                          CERT_QUERY_FORMAT_FLAG_BINARY, 0, NULL, NULL, NULL, &Store, &Message, NULL))
    {
        ok(FALSE, "%s: no signature, error 0x%lx\n", Name, GetLastError());
        return;
    }
    ok(CryptMsgGetParam(Message, CMSG_CERT_COUNT_PARAM, 0, &Count, &Size), "%s: error 0x%lx\n", Name, GetLastError());
    ok(Count == 1, "%s: %lu certificates\n", Name, Count);
    CheckSigner(Name, Message, Expected);
    ok(CryptMsgControl(Message, 0, CMSG_CTRL_VERIFY_SIGNATURE, Certificate->pCertInfo), "%s: wrong signature, error 0x%lx\n",
       Name, GetLastError());
    Size = 0;
    ok(CryptMsgGetParam(Message, CMSG_CONTENT_PARAM, 0, NULL, &Size), "%s: no content, error 0x%lx\n", Name,
       GetLastError());
    ok((Size > 200) == Expected->PageHashes, "%s: %lu bytes of content\n", Name, Size);
    CryptMsgClose(Message);
    CertCloseStore(Store, 0);
}

static BOOL
IsSigned(const WCHAR *Path)
{
    HCRYPTMSG Message;

    if (!CryptQueryObject(CERT_QUERY_OBJECT_FILE, Path, CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED,
                          CERT_QUERY_FORMAT_FLAG_BINARY, 0, NULL, NULL, NULL, NULL, &Message, NULL))
        return FALSE;
    CryptMsgClose(Message);
    return TRUE;
}

static void
FillRequest(const SIGN_REQUEST *Request, const WCHAR *Path, CRYPTUI_WIZ_DIGITAL_SIGN_INFO *Info,
            CRYPTUI_WIZ_DIGITAL_SIGN_EXTENDED_INFO *Extended)
{
    ZeroMemory(Info, sizeof(*Info));
    ZeroMemory(Extended, sizeof(*Extended));
    Info->dwSize = sizeof(*Info);
    Info->dwSubjectChoice = CRYPTUI_WIZ_DIGITAL_SIGN_SUBJECT_FILE;
    Info->pwszFileName = Path;
    Info->dwSigningCertChoice = CRYPTUI_WIZ_DIGITAL_SIGN_CERT;
    Info->pSigningCertContext = Request->Certificate;
    Info->dwAdditionalCertChoice = Request->Additional;
    Info->pSignExtInfo = Extended;
    Extended->dwSize = sizeof(*Extended);
    Extended->pwszDescription = Request->Description;
    Extended->pwszMoreInfoLocation = Request->Url;
    Extended->pszHashAlg = Request->Hash;
}

static void
TestSign(const char *Name, const SIGN_REQUEST *Request, const SIGN_EXPECTATION *Expected)
{
    CRYPTUI_WIZ_DIGITAL_SIGN_EXTENDED_INFO Extended;
    PCCRYPTUI_WIZ_DIGITAL_SIGN_CONTEXT Context = NULL;
    CRYPTUI_WIZ_DIGITAL_SIGN_INFO Info;
    TEST_FILE File;
    BOOL Success;

    CreateFileCopy(&File);
    FillRequest(Request, File.Path, &Info, &Extended);
    SetLastError(0xdeadbeef);
    Success = CryptUIWizDigitalSign(CRYPTUI_WIZ_NO_UI | Request->Flags, NULL, NULL, &Info, &Context);
    ok(Success, "%s: CryptUIWizDigitalSign failed, error 0x%lx\n", Name, GetLastError());
    ok(!Success || GetLastError() == ERROR_SUCCESS, "%s: error 0x%lx\n", Name, GetLastError());
    ok(!Success || Context != NULL, "%s: no context\n", Name);
    if (Context)
    {
        ok(Context->dwSize == sizeof(*Context), "%s: context size %lu\n", Name, Context->dwSize);
        ok(Context->cbBlob > 1000 && Context->pbBlob[0] == 0x30, "%s: message of %lu bytes\n", Name, Context->cbBlob);
        ok(CryptUIWizFreeDigitalSignContext(Context), "%s: CryptUIWizFreeDigitalSignContext failed\n", Name);
    }
    if (Success)
        CheckSignature(Name, File.Path, Request->Certificate, Expected);
    DeleteFileW(File.Path);
}

static void
TestHashes(PCCERT_CONTEXT Certificate)
{
    static const struct
    {
        const char *Hash;
        SIGN_EXPECTATION Expected;
    } Tests[] =
    {
        { NULL, { szOID_OIWSEC_sha1, OPUS_EMPTY, 10 } },
        { "", { szOID_OIWSEC_sha1, OPUS_EMPTY, 10 } },
        { "1.2.3", { szOID_OIWSEC_sha1, OPUS_EMPTY, 10 } },
        { "SHA256", { szOID_OIWSEC_sha1, OPUS_EMPTY, 10 } },
        { szOID_OIWSEC_sha1, { szOID_OIWSEC_sha1, OPUS_EMPTY, 10 } },
        { szOID_RSA_MD5, { szOID_RSA_MD5, OPUS_EMPTY, 10 } },
        { szOID_NIST_sha256, { szOID_NIST_sha256, OPUS_EMPTY, 10 } },
        { szOID_NIST_sha384, { szOID_NIST_sha256, OPUS_EMPTY, 10 } },
        { szOID_NIST_sha512, { szOID_NIST_sha256, OPUS_EMPTY, 10 } }
    };
    SIGN_REQUEST Request = { Certificate, NULL, L"", L"" };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Request.Hash = Tests[i].Hash;
        TestSign(Tests[i].Hash ? Tests[i].Hash : "no hash", &Request, &Tests[i].Expected);
    }
}

static void
TestOptions(PCCERT_CONTEXT Certificate)
{
    static const struct
    {
        const char *Name;
        SIGN_REQUEST Request;
        SIGN_EXPECTATION Expected;
    } Tests[] =
    {
        { "description", { NULL, szOID_NIST_sha256, L"Name", L"http://a.b/", 1 },
          { szOID_NIST_sha256, { 0x30, 0x1c, 0xa0, 0x0a, 0x80, 0x08, 0, 'N', 0, 'a', 0, 'm', 0, 'e', 0xa1, 0x0e, 0x80,
                                 0x0c, 'h', 't', 't', 'p', ':', '/', '/', 'a', '.', 'b', '/', ' ' }, 30 } },
        { "chain", { NULL, szOID_NIST_sha256, L"", L"", 1 }, { szOID_NIST_sha256, OPUS_EMPTY, 10 } },
        { "chain without root", { NULL, szOID_NIST_sha256, NULL, NULL, 2 }, { szOID_NIST_sha256, OPUS_NONE, 2 } },
        { "unknown choice", { NULL, szOID_NIST_sha256, NULL, NULL, 3 }, { szOID_NIST_sha256, OPUS_NONE, 2 } },
        { "page hashes", { NULL, szOID_NIST_sha256, L"", L"", 0, CRYPTUI_WIZ_DIGITAL_SIGN_INCLUDE_PAGE_HASHES },
          { szOID_NIST_sha256, OPUS_EMPTY, 10, TRUE } },
        { "no page hashes", { NULL, szOID_NIST_sha256, L"", L"", 0, CRYPTUI_WIZ_DIGITAL_SIGN_EXCLUDE_PAGE_HASHES },
          { szOID_NIST_sha256, OPUS_EMPTY, 10, FALSE } }
    };
    SIGN_REQUEST Request;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Request = Tests[i].Request;
        Request.Certificate = Certificate;
        TestSign(Tests[i].Name, &Request, &Tests[i].Expected);
    }
}

static void
CheckRefused(const char *Name, DWORD Flags, const CRYPTUI_WIZ_DIGITAL_SIGN_INFO *Info, DWORD Error)
{
    BOOL Success;

    SetLastError(0xdeadbeef);
    Success = CryptUIWizDigitalSign(Flags, NULL, NULL, Info, NULL);
    ok(!Success, "%s: the file was signed\n", Name);
    ok(GetLastError() == Error, "%s: error 0x%lx, expected 0x%lx\n", Name, GetLastError(), Error);
}

static void
TestRefusals(PCCERT_CONTEXT Certificate)
{
    SIGN_REQUEST Request = { Certificate, szOID_NIST_sha256, L"", L"" };
    CRYPTUI_WIZ_DIGITAL_SIGN_EXTENDED_INFO Extended;
    CRYPTUI_WIZ_DIGITAL_SIGN_INFO Good, Info;
    PCCERT_CONTEXT KeyLess;
    TEST_FILE File;

    CreateFileCopy(&File);
    FillRequest(&Request, File.Path, &Good, &Extended);
    CheckRefused("no parameters", CRYPTUI_WIZ_NO_UI, NULL, E_INVALIDARG);
    Info = Good;
    Info.dwSize = 0;
    CheckRefused("no size", CRYPTUI_WIZ_NO_UI, &Info, E_INVALIDARG);
    Info.dwSize = sizeof(Info) + 1;
    CheckRefused("large size", CRYPTUI_WIZ_NO_UI, &Info, E_INVALIDARG);
    Info = Good;
    Info.dwSubjectChoice = 0;
    CheckRefused("no subject", CRYPTUI_WIZ_NO_UI, &Info, E_INVALIDARG);
    Info.dwSubjectChoice = 3;
    CheckRefused("unknown subject", CRYPTUI_WIZ_NO_UI, &Info, E_INVALIDARG);
    Info = Good;
    Info.dwSigningCertChoice = 0;
    CheckRefused("no certificate", CRYPTUI_WIZ_NO_UI, &Info, E_INVALIDARG);
    Info.dwSigningCertChoice = 4;
    CheckRefused("unknown certificate", CRYPTUI_WIZ_NO_UI, &Info, E_INVALIDARG);
    Info = Good;
    Info.pwszFileName = NULL;
    CheckRefused("no file name", CRYPTUI_WIZ_NO_UI, &Info, E_INVALIDARG);
    Info.pwszFileName = L"C:\\LntNoSuchFile.exe";
    CheckRefused("missing file", CRYPTUI_WIZ_NO_UI, &Info, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
    Info = Good;
    KeyLess = CertCreateCertificateContext(X509_ASN_ENCODING, Certificate->pbCertEncoded, Certificate->cbCertEncoded);
    Info.pSigningCertContext = KeyLess;
    CheckRefused("no key", CRYPTUI_WIZ_NO_UI, &Info, CRYPT_E_NO_PROVIDER);
    CertFreeCertificateContext(KeyLess);
    SetFileAttributesW(File.Path, FILE_ATTRIBUTE_READONLY);
    CheckRefused("read-only file", CRYPTUI_WIZ_NO_UI, &Good, E_ACCESSDENIED);
    SetFileAttributesW(File.Path, FILE_ATTRIBUTE_NORMAL);
    ok(!IsSigned(File.Path), "a refused request signed the file\n");
    Info = Good;
    Info.pwszTimestampURL = L"http://127.0.0.1:1/x";
    CheckRefused("no time stamp server", CRYPTUI_WIZ_NO_UI, &Info, HRESULT_FROM_WIN32(12029));
    ok(IsSigned(File.Path), "the file has no signature\n");
    DeleteFileW(File.Path);
}

static void
TestDefaults(PCCERT_CONTEXT Certificate)
{
    static const SIGN_EXPECTATION Expected = { szOID_OIWSEC_sha1, OPUS_NONE, 2 };
    SIGN_REQUEST Request = { Certificate };
    CRYPTUI_WIZ_DIGITAL_SIGN_EXTENDED_INFO Extended;
    CRYPTUI_WIZ_DIGITAL_SIGN_INFO Info;
    TEST_FILE File;

    CreateFileCopy(&File);
    FillRequest(&Request, File.Path, &Info, &Extended);
    Info.pSignExtInfo = NULL;
    ok(CryptUIWizDigitalSign(CRYPTUI_WIZ_NO_UI, NULL, NULL, &Info, NULL), "error 0x%lx\n", GetLastError());
    CheckSignature("defaults", File.Path, Certificate, &Expected);
    DeleteFileW(File.Path);
}

static void
TestCertificate(PCCERT_CONTEXT Certificate)
{
    if (!Certificate)
        return;
    TestHashes(Certificate);
    TestOptions(Certificate);
    TestRefusals(Certificate);
    TestDefaults(Certificate);
    CertFreeCertificateContext(Certificate);
}

START_TEST(DigitalSign)
{
    NCRYPT_PROV_HANDLE Storage;
    NCRYPT_KEY_HANDLE StoredKey;
    SECURITY_STATUS Status;
    HCRYPTPROV Provider;
    DWORD Length = 2048;
    HCRYPTKEY Key;

    CryptAcquireContextW(&Provider, ContainerName, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_DELETEKEYSET);
    ok(CryptAcquireContextW(&Provider, ContainerName, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_NEWKEYSET),
       "CryptAcquireContextW failed, error 0x%lx\n", GetLastError());
    ok(CryptGenKey(Provider, AT_SIGNATURE, 2048 << 16, &Key), "CryptGenKey failed, error 0x%lx\n", GetLastError());
    TestCertificate(CreateCertificate(Provider, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, AT_SIGNATURE));
    CryptDestroyKey(Key);
    CryptReleaseContext(Provider, 0);
    CryptAcquireContextW(&Provider, ContainerName, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_DELETEKEYSET);

    Status = NCryptOpenStorageProvider(&Storage, MS_KEY_STORAGE_PROVIDER, 0);
    ok(Status == ERROR_SUCCESS, "NCryptOpenStorageProvider returned 0x%lx\n", Status);
    Status = NCryptCreatePersistedKey(Storage, &StoredKey, BCRYPT_RSA_ALGORITHM, ContainerName, 0,
                                      NCRYPT_OVERWRITE_KEY_FLAG);
    ok(Status == ERROR_SUCCESS, "NCryptCreatePersistedKey returned 0x%lx\n", Status);
    if (Status != ERROR_SUCCESS)
        return;
    NCryptSetProperty(StoredKey, NCRYPT_LENGTH_PROPERTY, (BYTE *)&Length, sizeof(Length), 0);
    Status = NCryptFinalizeKey(StoredKey, 0);
    ok(Status == ERROR_SUCCESS, "NCryptFinalizeKey returned 0x%lx\n", Status);
    TestCertificate(CreateCertificate(StoredKey, MS_KEY_STORAGE_PROVIDER, 0, 0));
    NCryptDeleteKey(StoredKey, 0);
    NCryptFreeObject(Storage);
}
