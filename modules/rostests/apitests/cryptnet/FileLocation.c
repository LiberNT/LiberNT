/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A file location is read for a program that asks for it and not for a certificate that names it
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <wincrypt.h>
#include <strsafe.h>

typedef struct
{
    HCRYPTPROV Provider;
    CERT_NAME_BLOB Name;
    BYTE NameData[128];
    CERT_PUBLIC_KEY_INFO *Key;
} ENTITY;

static ENTITY Root, Intermediate, Leaf;
static WCHAR Directory[MAX_PATH];
static DWORD Serial;
static BYTE Served[2048], ServedCrl[2048];
static DWORD ServedSize, ServedCrlSize;
static LONG ProbeRequests, IssuerRequests, CrlRequests;

static BOOL CreateEntity(ENTITY *Entity, PCWSTR Subject)
{
    DWORD Size = sizeof(Entity->NameData);
    HCRYPTKEY Key;

    if (!CryptAcquireContextW(&Entity->Provider, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) ||
        !CryptGenKey(Entity->Provider, AT_SIGNATURE, 2048 << 16, &Key))
        return FALSE;
    CryptDestroyKey(Key);
    if (!CertStrToNameW(X509_ASN_ENCODING, Subject, CERT_X500_NAME_STR, NULL, Entity->NameData, &Size, NULL))
        return FALSE;
    Entity->Name.pbData = Entity->NameData;
    Entity->Name.cbData = Size;
    return CryptExportPublicKeyInfoEx(Entity->Provider, AT_SIGNATURE, X509_ASN_ENCODING, (LPSTR)szOID_RSA_RSA, 0,
                                      NULL, NULL, &Size) &&
           (Entity->Key = HeapAlloc(GetProcessHeap(), 0, Size)) != NULL &&
           CryptExportPublicKeyInfo(Entity->Provider, AT_SIGNATURE, X509_ASN_ENCODING, Entity->Key, &Size);
}

static DWORD Sign(const ENTITY *Issuer, LPCSTR Type, const void *Info, BYTE *Encoded, DWORD Size)
{
    CERT_SIGNED_CONTENT_INFO Signed = { { 0 } };
    BYTE Signature[256];
    DWORD Length = sizeof(Signature);
    HCRYPTHASH Hash = 0;

    if (!CryptEncodeObjectEx(X509_ASN_ENCODING, Type, Info, CRYPT_ENCODE_ALLOC_FLAG, NULL,
                             &Signed.ToBeSigned.pbData, &Signed.ToBeSigned.cbData))
        return 0;
    Signed.SignatureAlgorithm.pszObjId = (LPSTR)szOID_RSA_SHA256RSA;
    Signed.Signature.pbData = Signature;
    if (!CryptCreateHash(Issuer->Provider, CALG_SHA_256, 0, 0, &Hash) ||
        !CryptHashData(Hash, Signed.ToBeSigned.pbData, Signed.ToBeSigned.cbData, 0) ||
        !CryptSignHashW(Hash, AT_SIGNATURE, NULL, 0, Signature, &Length))
        Size = 0;
    Signed.Signature.cbData = Length;
    if (Size && !CryptEncodeObjectEx(X509_ASN_ENCODING, X509_CERT, &Signed, 0, NULL, Encoded, &Size))
        Size = 0;
    CryptDestroyHash(Hash);
    LocalFree(Signed.ToBeSigned.pbData);
    return Size;
}

static PCCERT_CONTEXT CreateCertificate(const ENTITY *Subject, const ENTITY *Issuer, BOOL Ca, PCWSTR IssuerUrl,
                                        PCWSTR CrlUrl)
{
    CERT_BASIC_CONSTRAINTS2_INFO Constraints = { Ca };
    CERT_ACCESS_DESCRIPTION Access = { (LPSTR)szOID_PKIX_CA_ISSUERS, { CERT_ALT_NAME_URL } };
    CERT_AUTHORITY_INFO_ACCESS Authority = { 1, &Access };
    CERT_ALT_NAME_ENTRY Location = { CERT_ALT_NAME_URL };
    CRL_DIST_POINT Point = { { CRL_DIST_POINT_FULL_NAME } };
    CRL_DIST_POINTS_INFO Points = { 1, &Point };
    CERT_EXTENSION Extensions[3] = { { 0 } };
    CERT_INFO Info = { CERT_V3 };
    DWORD Number = ++Serial, Count = 0, Size, i;
    PCCERT_CONTEXT Context = NULL;
    BYTE Encoded[2048];
    BOOL Ret;
    struct
    {
        LPCSTR Identifier;
        LPCSTR Type;
        const void *Value;
    } Wanted[] =
    {
        { szOID_BASIC_CONSTRAINTS2, X509_BASIC_CONSTRAINTS2, &Constraints },
        { szOID_AUTHORITY_INFO_ACCESS, X509_AUTHORITY_INFO_ACCESS, IssuerUrl ? &Authority : NULL },
        { szOID_CRL_DIST_POINTS, X509_CRL_DIST_POINTS, CrlUrl ? &Points : NULL },
    };

    Access.AccessLocation.pwszURL = (LPWSTR)IssuerUrl;
    Location.pwszURL = (LPWSTR)CrlUrl;
    Point.DistPointName.FullName.cAltEntry = 1;
    Point.DistPointName.FullName.rgAltEntry = &Location;

    for (i = 0; i < ARRAYSIZE(Wanted); i++)
    {
        if (!Wanted[i].Value)
            continue;
        Extensions[Count].pszObjId = (LPSTR)Wanted[i].Identifier;
        Ret = CryptEncodeObjectEx(X509_ASN_ENCODING, Wanted[i].Type, Wanted[i].Value, CRYPT_ENCODE_ALLOC_FLAG, NULL,
                                  &Extensions[Count].Value.pbData, &Extensions[Count].Value.cbData);
        ok(Ret, "extension %s: CryptEncodeObjectEx failed with %#lx\n", Wanted[i].Identifier, GetLastError());
        if (!Ret)
            goto Done;
        Count++;
    }

    Info.SerialNumber.pbData = (BYTE *)&Number;
    Info.SerialNumber.cbData = sizeof(Number);
    Info.SignatureAlgorithm.pszObjId = (LPSTR)szOID_RSA_SHA256RSA;
    Info.Issuer = Issuer->Name;
    Info.Subject = Subject->Name;
    GetSystemTimeAsFileTime(&Info.NotBefore);
    Info.NotBefore.dwHighDateTime -= 200;
    Info.NotAfter = Info.NotBefore;
    Info.NotAfter.dwHighDateTime += 20000;
    Info.SubjectPublicKeyInfo = *Subject->Key;
    Info.cExtension = Count;
    Info.rgExtension = Extensions;

    Size = Sign(Issuer, X509_CERT_TO_BE_SIGNED, &Info, Encoded, sizeof(Encoded));
    if (Size)
        Context = CertCreateCertificateContext(X509_ASN_ENCODING, Encoded, Size);
    ok(Context != NULL, "no certificate, error %lu\n", GetLastError());

Done:
    for (i = 0; i < Count; i++)
        LocalFree(Extensions[i].Value.pbData);
    return Context;
}

static DWORD CreateCrl(BYTE *Encoded, DWORD Size)
{
    CRL_INFO Info = { CRL_V2 };

    Info.SignatureAlgorithm.pszObjId = (LPSTR)szOID_RSA_SHA256RSA;
    Info.Issuer = Root.Name;
    GetSystemTimeAsFileTime(&Info.ThisUpdate);
    Info.ThisUpdate.dwHighDateTime -= 100;
    Info.NextUpdate = Info.ThisUpdate;
    Info.NextUpdate.dwHighDateTime += 10000;
    return Sign(&Root, X509_CERT_CRL_TO_BE_SIGNED, &Info, Encoded, Size);
}

static void WriteTemporary(PCWSTR Name, const BYTE *Data, DWORD Size)
{
    WCHAR Path[MAX_PATH];
    DWORD Written = 0;
    HANDLE File;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s%s", Directory, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(File, Data, Size, &Written, NULL) && Written == Size, "WriteFile failed with %lu\n", GetLastError());
    CloseHandle(File);
}

static void DeleteTemporary(PCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s%s", Directory, Name);
    DeleteFileW(Path);
}

static void CheckRetrieval(PCWSTR Name, LPCSTR Type, DWORD Flags, DWORD Expected)
{
    void *Object = NULL;
    WCHAR Url[MAX_PATH + 16];
    DWORD Error;
    BOOL Ret;

    StringCchPrintfW(Url, ARRAYSIZE(Url), L"file://%s%s", Directory, Name);
    SetLastError(0xdeadbeef);
    Ret = CryptRetrieveObjectByUrlW(Url, Type, Flags, 0, &Object, NULL, NULL, NULL, NULL);
    Error = Ret ? ERROR_SUCCESS : GetLastError();
    ok(Error == Expected, "%ls flags %#lx: error %lu, expected %lu\n", Name, Flags, Error, Expected);
    if (!Ret)
        return;
    if (Type == CONTEXT_OID_CRL)
        CertFreeCRLContext(Object);
    else
        CertFreeCertificateContext(Object);
}

static void TestContentForms(PCCERT_CONTEXT Certificate, const BYTE *Crl, DWORD CrlSize)
{
    static const struct
    {
        PCWSTR Name;
        const char *AnsiName;
    } Files[] =
    {
        { L"program.cer", "program.cer" },
        { L"program.crl", "program.crl" },
    };
    DWORD i, Ansi, Error, Count, CrlCount, Flags;
    const void *Content;
    char UrlA[MAX_PATH + 16];
    WCHAR Url[MAX_PATH + 16];
    PCCRL_CONTEXT ListContext;
    PCCERT_CONTEXT Context;
    CRYPT_BLOB_ARRAY *Blobs;
    HCERTSTORE Store;
    DWORD Size;
    BOOL Ret;

    for (i = 0; i < ARRAYSIZE(Files); i++)
    {
        Content = i ? (const void *)Crl : Certificate->pbCertEncoded;
        Size = i ? CrlSize : Certificate->cbCertEncoded;
        StringCchPrintfW(Url, ARRAYSIZE(Url), L"file://%s%s", Directory, Files[i].Name);
        StringCchPrintfA(UrlA, ARRAYSIZE(UrlA), "file://%ls%s", Directory, Files[i].AnsiName);

        for (Ansi = 0; Ansi < 2; Ansi++)
        {
            winetest_push_context("%ls%s", Files[i].Name, Ansi ? " ANSI" : "");

            for (Flags = 0; Flags <= CRYPT_ENABLE_FILE_RETRIEVAL; Flags += CRYPT_ENABLE_FILE_RETRIEVAL)
            {
                Blobs = NULL;
                SetLastError(0xdeadbeef);
                Ret = Ansi ? CryptRetrieveObjectByUrlA(UrlA, NULL, Flags, 0, (void **)&Blobs, NULL, NULL, NULL, NULL)
                           : CryptRetrieveObjectByUrlW(Url, NULL, Flags, 0, (void **)&Blobs, NULL, NULL, NULL, NULL);
                Error = GetLastError();
                ok(Ret == !!Flags, "blob flags %#lx: returned %d, error %lu\n", Flags, Ret, Error);
                if (!Flags)
                    ok(Error == ERROR_NOT_SUPPORTED, "blob: error %lu\n", Error);
                if (Ret)
                {
                    ok(Blobs->cBlob == 1, "%lu blobs\n", Blobs->cBlob);
                    ok(Blobs->cBlob == 1 && Blobs->rgBlob[0].cbData == Size &&
                       !memcmp(Blobs->rgBlob[0].pbData, Content, Size), "the blob is not the file\n");
                    CryptMemFree(Blobs);
                }

                Store = NULL;
                SetLastError(0xdeadbeef);
                Ret = Ansi ? CryptRetrieveObjectByUrlA(UrlA, CONTEXT_OID_CAPI2_ANY, Flags, 0, (void **)&Store,
                                                       NULL, NULL, NULL, NULL)
                           : CryptRetrieveObjectByUrlW(Url, CONTEXT_OID_CAPI2_ANY, Flags, 0, (void **)&Store,
                                                       NULL, NULL, NULL, NULL);
                Error = GetLastError();
                ok(Ret == !!Flags, "any flags %#lx: returned %d, error %lu\n", Flags, Ret, Error);
                if (!Flags)
                    ok(Error == ERROR_NOT_SUPPORTED, "any: error %lu\n", Error);
                if (Ret)
                {
                    Count = CrlCount = 0;
                    for (Context = NULL; (Context = CertEnumCertificatesInStore(Store, Context)) != NULL;)
                        Count++;
                    for (ListContext = NULL; (ListContext = CertEnumCRLsInStore(Store, ListContext)) != NULL;)
                        CrlCount++;
                    ok(Count == !i && CrlCount == i, "%lu certificates, %lu CRLs\n", Count, CrlCount);
                    CertCloseStore(Store, 0);
                }
            }

            winetest_pop_context();
        }
    }
}

static void TestProgramRetrieval(void)
{
    static const DWORD Refused[] = { 0, CRYPT_AIA_RETRIEVAL, CRYPT_CACHE_ONLY_RETRIEVAL };
    char Url[MAX_PATH + 16];
    PCCERT_CONTEXT Certificate;
    BYTE Crl[2048];
    void *Object = NULL;
    DWORD Size, Error, i;
    BOOL Ret;

    Certificate = CreateCertificate(&Root, &Root, TRUE, NULL, NULL);
    Size = CreateCrl(Crl, sizeof(Crl));
    ok(Size != 0, "no CRL, error %lu\n", GetLastError());
    if (!Certificate || !Size)
        return;
    WriteTemporary(L"program.cer", Certificate->pbCertEncoded, Certificate->cbCertEncoded);
    WriteTemporary(L"program.crl", Crl, Size);

    for (i = 0; i < ARRAYSIZE(Refused); i++)
    {
        CheckRetrieval(L"program.cer", CONTEXT_OID_CERTIFICATE, Refused[i], ERROR_NOT_SUPPORTED);
        CheckRetrieval(L"program.crl", CONTEXT_OID_CRL, Refused[i], ERROR_NOT_SUPPORTED);
    }
    CheckRetrieval(L"missing.cer", CONTEXT_OID_CERTIFICATE, 0, ERROR_NOT_SUPPORTED);

    StringCchPrintfA(Url, ARRAYSIZE(Url), "file://%lsprogram.cer", Directory);
    SetLastError(0xdeadbeef);
    Ret = CryptRetrieveObjectByUrlA(Url, CONTEXT_OID_CERTIFICATE, 0, 0, &Object, NULL, NULL, NULL, NULL);
    Error = GetLastError();
    ok(!Ret && Error == ERROR_NOT_SUPPORTED, "returned %d, error %lu\n", Ret, Error);

    CheckRetrieval(L"program.cer", CONTEXT_OID_CERTIFICATE, CRYPT_ENABLE_FILE_RETRIEVAL, ERROR_SUCCESS);
    CheckRetrieval(L"program.crl", CONTEXT_OID_CRL, CRYPT_ENABLE_FILE_RETRIEVAL, ERROR_SUCCESS);
    CheckRetrieval(L"program.cer", CONTEXT_OID_CERTIFICATE, CRYPT_ENABLE_FILE_RETRIEVAL | CRYPT_AIA_RETRIEVAL,
                   ERROR_SUCCESS);
    CheckRetrieval(L"program.cer", CONTEXT_OID_CERTIFICATE, CRYPT_ENABLE_FILE_RETRIEVAL | CRYPT_CACHE_ONLY_RETRIEVAL,
                   ERROR_SUCCESS);
    CheckRetrieval(L"missing.cer", CONTEXT_OID_CERTIFICATE, CRYPT_ENABLE_FILE_RETRIEVAL, ERROR_FILE_NOT_FOUND);

    Ret = CryptRetrieveObjectByUrlA(Url, CONTEXT_OID_CERTIFICATE, CRYPT_ENABLE_FILE_RETRIEVAL, 0, &Object, NULL, NULL,
                                    NULL, NULL);
    ok(Ret, "CryptRetrieveObjectByUrlA failed with %lu\n", GetLastError());
    if (Ret)
        CertFreeCertificateContext(Object);

    TestContentForms(Certificate, Crl, Size);

    CertFreeCertificateContext(Certificate);
    DeleteTemporary(L"program.cer");
    DeleteTemporary(L"program.crl");
}

static HCERTSTORE CreateStoreWith(PCCERT_CONTEXT Certificate)
{
    HCERTSTORE Store;
    BOOL Ret;

    Store = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, NULL);
    ok(Store != NULL, "CertOpenStore failed with %#lx\n", GetLastError());
    if (!Store)
        return NULL;
    Ret = CertAddCertificateContextToStore(Store, Certificate, CERT_STORE_ADD_ALWAYS, NULL);
    ok(Ret, "CertAddCertificateContextToStore failed with %#lx\n", GetLastError());
    if (Ret)
        return Store;
    CertCloseStore(Store, 0);
    return NULL;
}

static void CheckChain(PCCERT_CONTEXT Certificate, HCERTSTORE Store, PCCERT_CONTEXT RootCertificate, DWORD Flags,
                       DWORD Error, DWORD Elements)
{
    CERT_CHAIN_ENGINE_CONFIG Config = { sizeof(Config) };
    CERT_CHAIN_PARA Para = { sizeof(Para) };
    PCCERT_CHAIN_CONTEXT Chain = NULL;
    HCERTCHAINENGINE Engine = NULL;
    BOOL Ret;

    Config.hExclusiveRoot = CreateStoreWith(RootCertificate);
    if (!Config.hExclusiveRoot)
        return;
    Ret = CertCreateCertificateChainEngine(&Config, &Engine);
    ok(Ret, "CertCreateCertificateChainEngine failed with %#lx\n", GetLastError());
    if (Ret)
    {
        Ret = CertGetCertificateChain(Engine, Certificate, NULL, Store, &Para, Flags, NULL, &Chain);
        ok(Ret, "CertGetCertificateChain failed with %#lx\n", GetLastError());
        if (Ret)
        {
            ok(Chain->TrustStatus.dwErrorStatus == Error, "chain error %#lx, expected %#lx\n",
               Chain->TrustStatus.dwErrorStatus, Error);
            ok(Chain->rgpChain[0]->cElement == Elements, "%lu elements, expected %lu\n",
               Chain->rgpChain[0]->cElement, Elements);
            CertFreeCertificateChain(Chain);
        }
        CertFreeCertificateChainEngine(Engine);
    }
    CertCloseStore(Config.hExclusiveRoot, 0);
}

static void TestIssuerLocation(PCWSTR Url, DWORD Flags, DWORD Error, DWORD Elements)
{
    PCCERT_CONTEXT RootCertificate, IntermediateCertificate, LeafCertificate;
    HCERTSTORE Store;

    winetest_push_context("%ls flags %#lx", Url, Flags);
    RootCertificate = CreateCertificate(&Root, &Root, TRUE, NULL, NULL);
    IntermediateCertificate = CreateCertificate(&Intermediate, &Root, TRUE, NULL, NULL);
    LeafCertificate = CreateCertificate(&Leaf, &Intermediate, FALSE, Url, NULL);
    if (RootCertificate && IntermediateCertificate && LeafCertificate)
    {
        WriteTemporary(L"issuer.cer", IntermediateCertificate->pbCertEncoded, IntermediateCertificate->cbCertEncoded);
        memcpy(Served, IntermediateCertificate->pbCertEncoded, IntermediateCertificate->cbCertEncoded);
        ServedSize = IntermediateCertificate->cbCertEncoded;

        CheckChain(LeafCertificate, NULL, RootCertificate, Flags, Error, Elements);

        Store = CreateStoreWith(IntermediateCertificate);
        if (Store)
        {
            CheckChain(LeafCertificate, Store, RootCertificate, Flags, CERT_TRUST_NO_ERROR, 3);
            CertCloseStore(Store, 0);
        }
        DeleteTemporary(L"issuer.cer");
    }
    CertFreeCertificateContext(RootCertificate);
    CertFreeCertificateContext(IntermediateCertificate);
    CertFreeCertificateContext(LeafCertificate);
    winetest_pop_context();
}

static void TestRevocationLocation(PCWSTR Url, DWORD Flags)
{
    PCCERT_CONTEXT RootCertificate, LeafCertificate;
    BYTE Crl[2048];
    DWORD Size;

    winetest_push_context("%ls flags %#lx", Url, Flags);
    RootCertificate = CreateCertificate(&Root, &Root, TRUE, NULL, NULL);
    LeafCertificate = CreateCertificate(&Leaf, &Root, FALSE, NULL, Url);
    Size = CreateCrl(Crl, sizeof(Crl));
    ok(Size != 0, "no CRL, error %lu\n", GetLastError());
    if (RootCertificate && LeafCertificate && Size)
    {
        WriteTemporary(L"revoked.crl", Crl, Size);
        CheckChain(LeafCertificate, NULL, RootCertificate, CERT_CHAIN_REVOCATION_CHECK_END_CERT | Flags,
                   CERT_TRUST_REVOCATION_STATUS_UNKNOWN | CERT_TRUST_IS_OFFLINE_REVOCATION, 2);
        CheckChain(LeafCertificate, NULL, RootCertificate, 0, CERT_TRUST_NO_ERROR, 2);
        DeleteTemporary(L"revoked.crl");
    }
    CertFreeCertificateContext(RootCertificate);
    CertFreeCertificateContext(LeafCertificate);
    winetest_pop_context();
}

static DWORD WINAPI ServeLocations(PVOID Context)
{
    SOCKET Listener = (SOCKET)Context, Socket;
    const BYTE *Content;
    char Buffer[2048];
    DWORD Length;
    int Size;

    while ((Socket = accept(Listener, NULL, NULL)) != INVALID_SOCKET)
    {
        Size = recv(Socket, Buffer, sizeof(Buffer) - 1, 0);
        Buffer[max(Size, 0)] = 0;
        if (strstr(Buffer, "/revoked.crl "))
        {
            InterlockedIncrement(&CrlRequests);
            Content = ServedCrl;
            Length = ServedCrlSize;
        }
        else
        {
            InterlockedIncrement(strstr(Buffer, "/issuer.cer ") ? &IssuerRequests : &ProbeRequests);
            Content = Served;
            Length = ServedSize;
        }
        Size = sprintf(Buffer, "HTTP/1.1 200 OK\r\nContent-Length: %lu\r\nConnection: close\r\n\r\n", Length);
        send(Socket, Buffer, Size, 0);
        send(Socket, (const char *)Content, Length, 0);
        shutdown(Socket, SD_SEND);
        while (recv(Socket, Buffer, sizeof(Buffer), 0) > 0)
            ;
        closesocket(Socket);
    }
    return 0;
}

static void TestWebCrlLocation(PCWSTR Url)
{
    PCCERT_CONTEXT RootCertificate, LeafCertificate;
    LONG Before = CrlRequests;

    RootCertificate = CreateCertificate(&Root, &Root, TRUE, NULL, NULL);
    LeafCertificate = CreateCertificate(&Leaf, &Root, FALSE, NULL, Url);
    ServedCrlSize = CreateCrl(ServedCrl, sizeof(ServedCrl));
    ok(ServedCrlSize != 0, "no CRL, error %lu\n", GetLastError());
    if (RootCertificate && LeafCertificate && ServedCrlSize)
    {
        CheckChain(LeafCertificate, NULL, RootCertificate, CERT_CHAIN_REVOCATION_CHECK_END_CERT, CERT_TRUST_NO_ERROR,
                   2);
        ok(CrlRequests > Before, "the CRL was not requested\n");
    }
    CertFreeCertificateContext(RootCertificate);
    CertFreeCertificateContext(LeafCertificate);
}

static void TestWebLocations(void)
{
    struct sockaddr_in Address = { 0 };
    int Length = sizeof(Address);
    PCCERT_CONTEXT Certificate;
    WCHAR Base[64], Url[96];
    void *Object = NULL;
    SOCKET Listener;
    HANDLE Thread;
    DWORD Error;
    LONG Before;
    BOOL Ret;

    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Ret = Listener != INVALID_SOCKET && !bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) &&
          !listen(Listener, 4) && !getsockname(Listener, (struct sockaddr *)&Address, &Length);
    ok(Ret, "cannot listen on 127.0.0.1 (%d)\n", WSAGetLastError());
    if (!Ret)
        return;
    Certificate = CreateCertificate(&Intermediate, &Root, TRUE, NULL, NULL);
    if (!Certificate)
        return;
    memcpy(Served, Certificate->pbCertEncoded, Certificate->cbCertEncoded);
    ServedSize = Certificate->cbCertEncoded;
    CertFreeCertificateContext(Certificate);
    Thread = CreateThread(NULL, 0, ServeLocations, (PVOID)Listener, 0, NULL);

    /* Locations of this run only, so that no cached object can answer for the server */
    StringCchPrintfW(Base, ARRAYSIZE(Base), L"http://127.0.0.1:%u/%lu-%lu", ntohs(Address.sin_port),
                     GetCurrentProcessId(), GetTickCount());
    StringCchPrintfW(Url, ARRAYSIZE(Url), L"%s/probe.cer", Base);
    SetLastError(0xdeadbeef);
    Ret = CryptRetrieveObjectByUrlW(Url, CONTEXT_OID_CERTIFICATE,
                                    CRYPT_WIRE_ONLY_RETRIEVAL | CRYPT_DONT_CACHE_RESULT, 60000, &Object, NULL, NULL,
                                    NULL, NULL);
    Error = GetLastError();
    if (!Ret && Error == ERROR_NOT_CONNECTED)
    {
        skip("Windows 11 retrieves nothing over HTTP without a network connection\n");
    }
    else
    {
        ok(Ret, "CryptRetrieveObjectByUrlW failed with %lu\n", Error);
        ok(ProbeRequests == 1, "%ld requests\n", ProbeRequests);
        if (Ret)
            CertFreeCertificateContext(Object);

        StringCchPrintfW(Url, ARRAYSIZE(Url), L"%s/issuer.cer", Base);
        Before = IssuerRequests;
        TestIssuerLocation(Url, 0, CERT_TRUST_NO_ERROR, 3);
        ok(IssuerRequests > Before, "the issuer was not requested\n");

        StringCchPrintfW(Url, ARRAYSIZE(Url), L"%s/revoked.crl", Base);
        TestWebCrlLocation(Url);
    }

    closesocket(Listener);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}

START_TEST(FileLocation)
{
    static const PCWSTR Schemes[] = { L"file", L"FILE", L"fil", L"fi" };
    WCHAR Temporary[MAX_PATH], Url[MAX_PATH + 32];
    WSADATA Wsa;
    DWORD i;

    GetTempPathW(ARRAYSIZE(Temporary), Temporary);
    GetLongPathNameW(Temporary, Temporary, ARRAYSIZE(Temporary));
    StringCchPrintfW(Directory, ARRAYSIZE(Directory), L"%slibernt-location-%lu\\", Temporary, GetCurrentProcessId());
    if (!CreateDirectoryW(Directory, NULL) ||
        !CreateEntity(&Root, L"CN=LiberNT Location Root") ||
        !CreateEntity(&Intermediate, L"CN=LiberNT Location Intermediate") ||
        !CreateEntity(&Leaf, L"CN=LiberNT Location Leaf"))
    {
        skip("Cannot prepare the certificates (%lu)\n", GetLastError());
        return;
    }
    WSAStartup(MAKEWORD(2, 2), &Wsa);

    TestProgramRetrieval();

    for (i = 0; i < ARRAYSIZE(Schemes); i++)
    {
        StringCchPrintfW(Url, ARRAYSIZE(Url), L"%s://%sissuer.cer", Schemes[i], Directory);
        TestIssuerLocation(Url, 0, CERT_TRUST_IS_PARTIAL_CHAIN, 1);
        TestIssuerLocation(Url, CERT_CHAIN_CACHE_ONLY_URL_RETRIEVAL, CERT_TRUST_IS_PARTIAL_CHAIN, 1);

        StringCchPrintfW(Url, ARRAYSIZE(Url), L"%s://%srevoked.crl", Schemes[i], Directory);
        TestRevocationLocation(Url, 0);
        TestRevocationLocation(Url, CERT_CHAIN_REVOCATION_CHECK_CACHE_ONLY);
    }

    TestWebLocations();

    WSACleanup();
    RemoveDirectoryW(Directory);
}
