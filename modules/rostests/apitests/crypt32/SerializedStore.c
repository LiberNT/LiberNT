/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the properties a serialized certificate store keeps and the order it reads them in
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <wincrypt.h>

#define CERT_ELEMENT_PROP_ID 32

static const BYTE BigCert[] = { 0x30, 0x7a, 0x02, 0x01, 0x01, 0x30, 0x02, 0x06,
 0x00, 0x30, 0x15, 0x31, 0x13, 0x30, 0x11, 0x06, 0x03, 0x55, 0x04, 0x03, 0x13,
 0x0a, 0x4a, 0x75, 0x61, 0x6e, 0x20, 0x4c, 0x61, 0x6e, 0x67, 0x00, 0x30, 0x22,
 0x18, 0x0f, 0x31, 0x36, 0x30, 0x31, 0x30, 0x31, 0x30, 0x31, 0x30, 0x30, 0x30,
 0x30, 0x30, 0x30, 0x5a, 0x18, 0x0f, 0x31, 0x36, 0x30, 0x31, 0x30, 0x31, 0x30,
 0x31, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x5a, 0x30, 0x15, 0x31, 0x13, 0x30,
 0x11, 0x06, 0x03, 0x55, 0x04, 0x03, 0x13, 0x0a, 0x4a, 0x75, 0x61, 0x6e, 0x20,
 0x4c, 0x61, 0x6e, 0x67, 0x00, 0x30, 0x07, 0x30, 0x02, 0x06, 0x00, 0x03, 0x01,
 0x00, 0xa3, 0x16, 0x30, 0x14, 0x30, 0x12, 0x06, 0x03, 0x55, 0x1d, 0x13, 0x01,
 0x01, 0xff, 0x04, 0x08, 0x30, 0x06, 0x01, 0x01, 0xff, 0x02, 0x01, 0x01 };

static const WCHAR FriendlyName[] = L"Probe";
static BYTE Buffer[1024];

static BOOL
HasProperty(
    _In_ PCCERT_CONTEXT Context,
    _In_ DWORD PropId)
{
    DWORD Id = 0;

    while ((Id = CertEnumCertificateContextProperties(Context, Id)))
    {
        if (Id == PropId)
            return TRUE;
    }
    return FALSE;
}

static ULONG
CountProperties(
    _In_ PCCERT_CONTEXT Context)
{
    DWORD Id = 0;
    ULONG Count = 0;

    while ((Id = CertEnumCertificateContextProperties(Context, Id)))
        Count++;
    return Count;
}

static DWORD
SavedSize(
    _In_ HCERTSTORE Store)
{
    CRYPT_DATA_BLOB Blob = { 0, NULL };

    ok(CertSaveStore(Store, X509_ASN_ENCODING, CERT_STORE_SAVE_AS_STORE, CERT_STORE_SAVE_TO_MEMORY, &Blob, 0),
       "CertSaveStore failed: %#lx\n", GetLastError());
    return Blob.cbData;
}

static ULONG
CountCertificates(
    _In_ HCERTSTORE Store)
{
    PCCERT_CONTEXT Context = NULL;
    ULONG Count = 0;

    while ((Context = CertEnumCertificatesInStore(Store, Context)))
        Count++;
    return Count;
}

static DWORD
PutElement(
    _In_ DWORD Offset,
    _In_ DWORD PropId,
    _In_reads_bytes_(Size) const void *Data,
    _In_ DWORD Size)
{
    DWORD Header[3] = { PropId, 1, Size };

    memcpy(Buffer + Offset, Header, sizeof(Header));
    memcpy(Buffer + Offset + sizeof(Header), Data, Size);
    return Offset + sizeof(Header) + Size;
}

static DWORD
StartStore(VOID)
{
    static const DWORD FileHeader[2] = { 0, 0x54524543 };

    memcpy(Buffer, FileHeader, sizeof(FileHeader));
    return sizeof(FileHeader);
}

static DWORD
EndStore(
    _In_ DWORD Offset)
{
    memset(Buffer + Offset, 0, 12);
    return Offset + 12;
}

static HCERTSTORE
OpenSerialized(
    _In_ DWORD Size)
{
    CRYPT_DATA_BLOB Blob = { Size, Buffer };

    return CertOpenStore(CERT_STORE_PROV_SERIALIZED, 0, 0, 0, &Blob);
}

static void
TestHashProperty(VOID)
{
    PCCERT_CONTEXT Context, Created;
    HCERTSTORE Store;
    BYTE Hash[20];
    DWORD Size = sizeof(Hash);
    BOOL Ret;

    Store = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, NULL);
    ok(CertAddEncodedCertificateToStore(Store, X509_ASN_ENCODING, BigCert, sizeof(BigCert), CERT_STORE_ADD_ALWAYS,
       &Context), "add failed: %#lx\n", GetLastError());
    ok(!CountProperties(Context), "added certificate has %lu properties\n", CountProperties(Context));
    ok(SavedSize(Store) == 156, "saved size %lu without a hash\n", SavedSize(Store));
    ok(CertGetCertificateContextProperty(Context, CERT_HASH_PROP_ID, Hash, &Size), "hash failed: %#lx\n",
       GetLastError());
    ok(HasProperty(Context, CERT_HASH_PROP_ID), "the computed hash is not kept\n");
    ok(SavedSize(Store) == 188, "saved size %lu with a computed hash\n", SavedSize(Store));
    CertFreeCertificateContext(Context);
    CertCloseStore(Store, 0);

    Store = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, NULL);
    Created = CertCreateCertificateContext(X509_ASN_ENCODING, BigCert, sizeof(BigCert));
    ok(CertAddCertificateContextToStore(Store, Created, CERT_STORE_ADD_NEW, NULL), "add new failed: %#lx\n",
       GetLastError());
    ok(!CountProperties(Created), "adding left %lu properties on the source\n", CountProperties(Created));
    CertFreeCertificateContext(Created);
    Context = CertEnumCertificatesInStore(Store, NULL);
    ok(Context && !CountProperties(Context), "stored certificate has properties\n");
    CertFreeCertificateContext(Context);
    ok(SavedSize(Store) == 156, "saved size %lu after add new\n", SavedSize(Store));
    Ret = CertAddEncodedCertificateToStore(Store, X509_ASN_ENCODING, BigCert, sizeof(BigCert), CERT_STORE_ADD_NEW,
                                           NULL);
    ok(!Ret, "adding a duplicate succeeded\n");
    ok(CountCertificates(Store) == 1, "%lu certificates after a duplicate\n", CountCertificates(Store));
    Context = CertEnumCertificatesInStore(Store, NULL);
    ok(Context && HasProperty(Context, CERT_HASH_PROP_ID), "looking for a duplicate kept no hash on the stored certificate\n");
    CertFreeCertificateContext(Context);
    ok(SavedSize(Store) == 188, "saved size %lu after a duplicate\n", SavedSize(Store));
    CertCloseStore(Store, 0);
}

static void
TestReadOrder(VOID)
{
    PCCERT_CONTEXT Context;
    HCERTSTORE Store;
    DWORD Offset;

    Offset = EndStore(PutElement(StartStore(), CERT_ELEMENT_PROP_ID, BigCert, sizeof(BigCert)));
    Store = OpenSerialized(Offset);
    ok(Store != NULL, "certificate only: %#lx\n", GetLastError());
    if (Store)
    {
        Context = CertEnumCertificatesInStore(Store, NULL);
        ok(Context && !CountProperties(Context), "reading added properties\n");
        CertFreeCertificateContext(Context);
        ok(SavedSize(Store) == 156, "certificate only: saved size %lu\n", SavedSize(Store));
        CertCloseStore(Store, 0);
    }

    Offset = PutElement(StartStore(), CERT_ELEMENT_PROP_ID, BigCert, sizeof(BigCert));
    Offset = EndStore(PutElement(Offset, CERT_ELEMENT_PROP_ID, BigCert, sizeof(BigCert)));
    Store = OpenSerialized(Offset);
    ok(Store != NULL, "certificate twice: %#lx\n", GetLastError());
    if (Store)
    {
        ok(CountCertificates(Store) == 2, "certificate twice: %lu certificates\n", CountCertificates(Store));
        ok(SavedSize(Store) == 292, "certificate twice: saved size %lu\n", SavedSize(Store));
        CertCloseStore(Store, 0);
    }

    Offset = PutElement(StartStore(), CERT_FRIENDLY_NAME_PROP_ID, FriendlyName, sizeof(FriendlyName));
    Offset = EndStore(PutElement(Offset, CERT_ELEMENT_PROP_ID, BigCert, sizeof(BigCert)));
    Store = OpenSerialized(Offset);
    ok(Store != NULL, "property first: %#lx\n", GetLastError());
    if (Store)
    {
        ok(CountCertificates(Store) == 1, "property first: %lu certificates\n", CountCertificates(Store));
        Context = CertEnumCertificatesInStore(Store, NULL);
        ok(Context && CountProperties(Context) == 1 && HasProperty(Context, CERT_FRIENDLY_NAME_PROP_ID),
           "property first: the name is not on the certificate\n");
        CertFreeCertificateContext(Context);
        ok(SavedSize(Store) == 180, "property first: saved size %lu\n", SavedSize(Store));
        CertCloseStore(Store, 0);
    }

    Offset = PutElement(StartStore(), CERT_ELEMENT_PROP_ID, BigCert, sizeof(BigCert));
    Offset = EndStore(PutElement(Offset, CERT_FRIENDLY_NAME_PROP_ID, FriendlyName, sizeof(FriendlyName)));
    SetLastError(0xdeadbeef);
    Store = OpenSerialized(Offset);
    ok(Store == NULL && GetLastError() == CRYPT_E_FILE_ERROR, "property last: store %p, error %#lx\n", Store,
       GetLastError());
    if (Store)
        CertCloseStore(Store, 0);
}

static void
TestRoundTrip(VOID)
{
    CRYPT_DATA_BLOB Name = { sizeof(FriendlyName), (BYTE *)FriendlyName }, Blob = { 0, NULL };
    PCCERT_CONTEXT Context;
    HCERTSTORE Store;
    BYTE Hash[20];
    DWORD Size = sizeof(Hash);

    Store = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, NULL);
    ok(CertAddEncodedCertificateToStore(Store, X509_ASN_ENCODING, BigCert, sizeof(BigCert), CERT_STORE_ADD_ALWAYS,
       &Context), "add failed: %#lx\n", GetLastError());
    ok(CertSetCertificateContextProperty(Context, CERT_FRIENDLY_NAME_PROP_ID, 0, &Name), "name failed: %#lx\n",
       GetLastError());
    ok(CertGetCertificateContextProperty(Context, CERT_HASH_PROP_ID, Hash, &Size), "hash failed: %#lx\n",
       GetLastError());
    CertFreeCertificateContext(Context);
    ok(CertSaveStore(Store, X509_ASN_ENCODING, CERT_STORE_SAVE_AS_STORE, CERT_STORE_SAVE_TO_MEMORY, &Blob, 0),
       "size failed: %#lx\n", GetLastError());
    ok(Blob.cbData == 212 && Blob.cbData <= sizeof(Buffer), "saved size %lu\n", Blob.cbData);
    Blob.pbData = Buffer;
    ok(CertSaveStore(Store, X509_ASN_ENCODING, CERT_STORE_SAVE_AS_STORE, CERT_STORE_SAVE_TO_MEMORY, &Blob, 0),
       "save failed: %#lx\n", GetLastError());
    CertCloseStore(Store, 0);

    Store = OpenSerialized(Blob.cbData);
    ok(Store != NULL, "reopen failed: %#lx\n", GetLastError());
    if (!Store)
        return;
    Context = CertEnumCertificatesInStore(Store, NULL);
    ok(Context && CountProperties(Context) == 2 && HasProperty(Context, CERT_HASH_PROP_ID) &&
       HasProperty(Context, CERT_FRIENDLY_NAME_PROP_ID), "reopened certificate lost its properties\n");
    CertFreeCertificateContext(Context);
    ok(SavedSize(Store) == 212, "reopened saved size %lu\n", SavedSize(Store));
    CertCloseStore(Store, 0);
}

START_TEST(SerializedStore)
{
    TestHashProperty();
    TestReadOrder();
    TestRoundTrip();
}
