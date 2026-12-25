/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which provider SignerSign gives to the subject interface package
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <wincrypt.h>
#include <ncrypt.h>
#include <wintrust.h>
#include <mssip.h>
#include <strsafe.h>
#include <wine/mssign.h>

#ifndef SIGNER_SUBJECT_FILE
#define SIGNER_SUBJECT_FILE 1
#endif

#ifdef _M_IX86
#define EXPORT_NAME(Name, Bytes) ((PWSTR)Name L"@" Bytes)
#else
#define EXPORT_NAME(Name, Bytes) ((PWSTR)Name)
#endif

typedef HRESULT (WINAPI *PFN_SIGNER_SIGN)(SIGNER_SUBJECT_INFO *, SIGNER_CERT *, SIGNER_SIGNATURE_INFO *,
                                          SIGNER_PROVIDER_INFO *, const WCHAR *, CRYPT_ATTRIBUTES *, void *);

typedef struct
{
    DWORD Calls;
    HCRYPTPROV Provider;
    DWORD Type;
    CHAR Name[128];
    BOOL Hashed;
} SEEN_PROVIDER;

static GUID TestSubject = { 0x6f0c7f52, 0x3a0e, 0x4c0b, { 0x9a, 0x51, 0x27, 0x6d, 0x0c, 0x4e, 0x11, 0x83 } };
static const char TestContent[] = "LiberNT SubjectProvider test";
static WCHAR Container[64];
static SEEN_PROVIDER Seen;
static ALG_ID SignedHash;
static DWORD StoredSize;

__declspec(dllexport) BOOL WINAPI
TestIsMyFile(HANDLE File, GUID *Subject)
{
    char Data[sizeof(TestContent)] = "";
    DWORD Read = 0;

    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    if (!ReadFile(File, Data, sizeof(Data), &Read, NULL) || Read != sizeof(Data) || memcmp(Data, TestContent, Read))
        return FALSE;
    *Subject = TestSubject;
    return TRUE;
}

__declspec(dllexport) BOOL WINAPI
TestGetMessage(SIP_SUBJECTINFO *Subject, DWORD *Encoding, DWORD Index, DWORD *Size, BYTE *Data)
{
    SetLastError(TRUST_E_NOSIGNATURE);
    return FALSE;
}

__declspec(dllexport) BOOL WINAPI
TestPutMessage(SIP_SUBJECTINFO *Subject, DWORD Encoding, DWORD *Index, DWORD Size, BYTE *Data)
{
    StoredSize = Size;
    return TRUE;
}

__declspec(dllexport) BOOL WINAPI
TestRemoveMessage(SIP_SUBJECTINFO *Subject, DWORD Index)
{
    return TRUE;
}

__declspec(dllexport) BOOL WINAPI
TestVerifyDigest(SIP_SUBJECTINFO *Subject, SIP_INDIRECT_DATA *Data)
{
    return TRUE;
}

__declspec(dllexport) BOOL WINAPI
TestCreateDigest(SIP_SUBJECTINFO *Subject, DWORD *Size, SIP_INDIRECT_DATA *Data)
{
    static BYTE Value[] = { 0x30, 0x00 };
    static BYTE Digest[64];
    HCRYPTHASH Hash = 0;
    DWORD Length;

    Seen.Calls++;
    Seen.Provider = Subject->hProv;
    if (Seen.Provider)
    {
        Length = sizeof(Seen.Type);
        CryptGetProvParam(Seen.Provider, PP_PROVTYPE, (BYTE *)&Seen.Type, &Length, 0);
        Length = sizeof(Seen.Name);
        CryptGetProvParam(Seen.Provider, PP_NAME, (BYTE *)Seen.Name, &Length, 0);
        Seen.Hashed = CryptCreateHash(Seen.Provider, SignedHash, 0, 0, &Hash);
        if (Hash)
            CryptDestroyHash(Hash);
    }
    if (!Data)
    {
        *Size = sizeof(*Data);
        return TRUE;
    }
    ZeroMemory(Data, sizeof(*Data));
    Data->Data.pszObjId = (PSTR)"1.3.6.1.4.1.311.2.1.30";
    Data->Data.Value.cbData = sizeof(Value);
    Data->Data.Value.pbData = Value;
    Data->DigestAlgorithm.pszObjId = Subject->DigestAlgorithm.pszObjId;
    Data->Digest.cbData = !strcmp(Subject->DigestAlgorithm.pszObjId, szOID_NIST_sha256) ? 32 : 20;
    Data->Digest.pbData = Digest;
    return TRUE;
}

static PCCERT_CONTEXT
CreateCertificate(HCRYPTPROV_OR_NCRYPT_KEY_HANDLE Key, PCWSTR ProviderName, DWORD Type, DWORD KeySpec, PCSTR Algorithm)
{
    CRYPT_KEY_PROV_INFO Info = { Container, (PWSTR)ProviderName, Type, 0, 0, NULL, KeySpec };
    CRYPT_ALGORITHM_IDENTIFIER Identifier = { (PSTR)Algorithm };
    BYTE Data[256];
    CERT_NAME_BLOB Name = { sizeof(Data), Data };
    PCCERT_CONTEXT Certificate;

    CertStrToNameW(X509_ASN_ENCODING, L"CN=LiberNT SubjectProvider test", CERT_X500_NAME_STR, NULL, Data, &Name.cbData, NULL);
    Certificate = CertCreateSelfSignCertificate(Key, &Name, 0, &Info, &Identifier, NULL, NULL, NULL);
    ok(Certificate != NULL, "%ls: CertCreateSelfSignCertificate failed with 0x%lx\n", ProviderName, GetLastError());
    return Certificate;
}

static void
CheckSign(PFN_SIGNER_SIGN Sign, PCWSTR Path, PCCERT_CONTEXT Certificate, PCSTR Name, ALG_ID Algorithm)
{
    DWORD Index = 0;
    SIGNER_FILE_INFO File = { sizeof(File), Path, NULL };
    SIGNER_SUBJECT_INFO Subject = { sizeof(Subject), &Index, SIGNER_SUBJECT_FILE };
    SIGNER_CERT_STORE_INFO Store = { sizeof(Store), Certificate, SIGNER_CERT_POLICY_CHAIN, NULL };
    SIGNER_CERT Signer = { sizeof(Signer), SIGNER_CERT_STORE };
    SIGNER_SIGNATURE_INFO Signature = { sizeof(Signature), Algorithm, SIGNER_NO_ATTR };
    HRESULT Result;

    if (!Certificate)
        return;
    Subject.pSignerFileInfo = &File;
    Signer.pCertStoreInfo = &Store;
    ZeroMemory(&Seen, sizeof(Seen));
    StoredSize = 0;
    SignedHash = Algorithm;
    Result = Sign(&Subject, &Signer, &Signature, NULL, NULL, NULL, NULL);
    ok(Result == S_OK, "%s, hash 0x%x: SignerSign returned 0x%lx\n", Name, Algorithm, Result);
    ok(StoredSize != 0, "%s, hash 0x%x: no signature was stored\n", Name, Algorithm);
    ok(Seen.Calls != 0, "%s, hash 0x%x: no digest was created\n", Name, Algorithm);
    ok(Seen.Provider != 0, "%s, hash 0x%x: no provider was given\n", Name, Algorithm);
    ok(Seen.Hashed, "%s, hash 0x%x: the provider has no such hash\n", Name, Algorithm);
    ok(Seen.Type == PROV_RSA_AES, "%s, hash 0x%x: provider type %lu\n", Name, Algorithm, Seen.Type);
    ok(!strcmp(Seen.Name, MS_ENH_RSA_AES_PROV_A), "%s, hash 0x%x: provider '%s'\n", Name, Algorithm, Seen.Name);
}

static void
TestProviderKey(PFN_SIGNER_SIGN Sign, PCWSTR Path, PCWSTR ProviderName, DWORD Type, ALG_ID Algorithm, PCSTR Name)
{
    HCRYPTPROV Provider = 0;
    HCRYPTKEY Key = 0;
    PCCERT_CONTEXT Certificate;
    BOOL Success;

    Success = CryptAcquireContextW(&Provider, Container, ProviderName, Type, CRYPT_NEWKEYSET);
    ok(Success, "%s: CryptAcquireContextW failed with 0x%lx\n", Name, GetLastError());
    if (!Success)
        return;
    Success = CryptGenKey(Provider, AT_SIGNATURE, 1024 << 16, &Key);
    ok(Success, "%s: CryptGenKey failed with 0x%lx\n", Name, GetLastError());
    Certificate = CreateCertificate(Provider, ProviderName, Type, AT_SIGNATURE,
                                    Algorithm == CALG_SHA1 ? szOID_RSA_SHA1RSA : szOID_RSA_SHA256RSA);
    CheckSign(Sign, Path, Certificate, Name, Algorithm);
    CertFreeCertificateContext(Certificate);
    CryptDestroyKey(Key);
    CryptReleaseContext(Provider, 0);
    CryptAcquireContextW(&Provider, Container, ProviderName, Type, CRYPT_DELETEKEYSET);
}

static void
TestStoredKey(PFN_SIGNER_SIGN Sign, PCWSTR Path)
{
    NCRYPT_PROV_HANDLE Provider = 0;
    NCRYPT_KEY_HANDLE Key = 0;
    PCCERT_CONTEXT Certificate;
    SECURITY_STATUS Status;

    Status = NCryptOpenStorageProvider(&Provider, MS_KEY_STORAGE_PROVIDER, 0);
    ok(Status == ERROR_SUCCESS, "NCryptOpenStorageProvider returned 0x%lx\n", Status);
    Status = NCryptCreatePersistedKey(Provider, &Key, BCRYPT_RSA_ALGORITHM, Container, 0, 0);
    ok(Status == ERROR_SUCCESS, "NCryptCreatePersistedKey returned 0x%lx\n", Status);
    Status = NCryptFinalizeKey(Key, NCRYPT_SILENT_FLAG);
    ok(Status == ERROR_SUCCESS, "NCryptFinalizeKey returned 0x%lx\n", Status);
    Certificate = CreateCertificate(Key, MS_KEY_STORAGE_PROVIDER, 0, 0, szOID_RSA_SHA256RSA);
    CheckSign(Sign, Path, Certificate, "stored key", CALG_SHA1);
    CheckSign(Sign, Path, Certificate, "stored key", CALG_SHA_256);
    CertFreeCertificateContext(Certificate);
    Status = NCryptDeleteKey(Key, NCRYPT_SILENT_FLAG);
    ok(Status == ERROR_SUCCESS, "NCryptDeleteKey returned 0x%lx\n", Status);
    NCryptFreeObject(Provider);
}

START_TEST(SubjectProvider)
{
    WCHAR Self[MAX_PATH], Path[MAX_PATH];
    SIP_ADD_NEWPROVIDER Package = { sizeof(Package), &TestSubject, Self };
    PFN_SIGNER_SIGN Sign;
    HMODULE Module;
    HANDLE File;
    DWORD Written = 0;
    BOOL Success;

    Module = LoadLibraryW(L"mssign32.dll");
    Sign = Module ? (PFN_SIGNER_SIGN)GetProcAddress(Module, "SignerSign") : NULL;
    ok(Sign != NULL, "SignerSign is not available\n");
    if (!Sign)
        return;

    GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self));
    Package.pwszIsFunctionName = EXPORT_NAME(L"TestIsMyFile", L"8");
    Package.pwszGetFuncName = EXPORT_NAME(L"TestGetMessage", L"20");
    Package.pwszPutFuncName = EXPORT_NAME(L"TestPutMessage", L"20");
    Package.pwszCreateFuncName = EXPORT_NAME(L"TestCreateDigest", L"12");
    Package.pwszVerifyFuncName = EXPORT_NAME(L"TestVerifyDigest", L"8");
    Package.pwszRemoveFuncName = EXPORT_NAME(L"TestRemoveMessage", L"8");
    Success = CryptSIPAddProvider(&Package);
    ok(Success, "CryptSIPAddProvider failed with 0x%lx\n", GetLastError());
    if (!Success)
    {
        skip("The test needs an administrator\n");
        return;
    }

    StringCchPrintfW(Container, ARRAYSIZE(Container), L"LiberNT SubjectProvider %lu", GetCurrentProcessId());
    GetTempPathW(ARRAYSIZE(Path), Path);
    StringCchCatW(Path, ARRAYSIZE(Path), Container);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    Success = WriteFile(File, TestContent, sizeof(TestContent), &Written, NULL);
    ok(Success && Written == sizeof(TestContent), "WriteFile failed with %lu\n", GetLastError());
    CloseHandle(File);

    TestProviderKey(Sign, Path, MS_DEF_PROV_W, PROV_RSA_FULL, CALG_SHA1, "base provider key");
    TestProviderKey(Sign, Path, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CALG_SHA1, "AES provider key");
    TestProviderKey(Sign, Path, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CALG_SHA_256, "AES provider key");
    TestStoredKey(Sign, Path);

    ok(DeleteFileW(Path), "DeleteFileW failed with %lu\n", GetLastError());
    CryptSIPRemoveProvider(&TestSubject);
    FreeLibrary(Module);
}
