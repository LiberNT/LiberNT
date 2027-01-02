/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the installation of signed packages and bundles with PackageManager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "winrt_apitest.h"

#define WIDL_using_Windows_ApplicationModel
#define WIDL_using_Windows_Management_Deployment
#include <windows.management.deployment.h>
#include <lm.h>
#include <appmodel.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <mssip.h>
#include <softpub.h>
#include <strsafe.h>
#include <ndk/rtlfuncs.h>

/* The test makes its packages: stored files, sizes after the data and a ZIP64 end, as the SDK tools write them */
#define HASH_SIZE 32
#define TAG_SIZE 4
#define TAIL_SIZE (56 + 20 + 22)
#define MAX_PACKAGE_SIZE 0x8000

#define PUBLISHER L"CN=LiberNT SignedPackage"
#define OTHER_PUBLISHER L"CN=LiberNT SignedPackage 2"
#define PACKAGE_NAME L"LiberNT.SignedPackage"

#ifndef FSCTL_REQUEST_OPLOCK
#define FSCTL_REQUEST_OPLOCK CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 144, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define OPLOCK_LEVEL_CACHE_READ 1
#define OPLOCK_LEVEL_CACHE_HANDLE 2
#define REQUEST_OPLOCK_INPUT_FLAG_REQUEST 1
#define REQUEST_OPLOCK_CURRENT_VERSION 1

typedef struct _REQUEST_OPLOCK_INPUT_BUFFER
{
    WORD StructureVersion;
    WORD StructureLength;
    DWORD RequestedOplockLevel;
    DWORD Flags;
} REQUEST_OPLOCK_INPUT_BUFFER;

typedef struct _REQUEST_OPLOCK_OUTPUT_BUFFER
{
    WORD StructureVersion;
    WORD StructureLength;
    DWORD OriginalOplockLevel;
    DWORD NewOplockLevel;
    DWORD Flags;
    ACCESS_MASK AccessMode;
    WORD ShareMode;
} REQUEST_OPLOCK_OUTPUT_BUFFER;
#endif

typedef enum _CHANGE
{
    CHANGE_NONE,
    CHANGE_NOT_SIGNED,
    CHANGE_CONTENTS,
    CHANGE_BLOCK_HASH,
    CHANGE_BLOCK_MAP_DIGEST,
    CHANGE_DIRECTORY
} CHANGE;

typedef struct _RECIPE
{
    PCWSTR Version;
    PCWSTR Architecture;
    PCWSTR Publisher;
    PCSTR Dependency;
    /* One more file, with its name in the block map and in the ZIP file */
    PCSTR ExtraName;
    PCSTR ExtraEntry;
    PCSTR Text;
    UINT Signer;
    CHANGE Change;
} RECIPE;

typedef struct _PACKAGE
{
    BYTE Data[MAX_PACKAGE_SIZE];
    DWORD Size;
    BYTE Directory[0x1000];
    DWORD DirectorySize;
    DWORD Count;
    CHAR BlockMap[4096];
} PACKAGE;

static const GUID PackageSubject = { 0x0AC5DF4B, 0xCE07, 0x4DE2, { 0xB7, 0x6E, 0x23, 0xC8, 0x39, 0xA0, 0x9F, 0xD1 } };
static const GUID BundleSubject = { 0x0F5F58B3, 0xAADE, 0x4B9A, { 0xA4, 0x34, 0x95, 0x74, 0x2D, 0x92, 0xEC, 0xEB } };
static const WCHAR Container[] = L"LiberNT SignedPackage test";
static HCRYPTPROV Provider;
static PCCERT_CONTEXT Certificates[2];
static WCHAR TempDir[MAX_PATH];

static const CHAR Types[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n"
    "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
    "<Default Extension=\"png\" ContentType=\"image/png\"/><Default Extension=\"txt\" ContentType=\"text/plain\"/>"
    "<Default Extension=\"exe\" ContentType=\"application/x-msdownload\"/>"
    "<Default Extension=\"msix\" ContentType=\"application/vnd.ms-appx\"/>"
    "<Default Extension=\"xml\" ContentType=\"application/vnd.ms-appx.%s+xml\"/>"
    "<Override PartName=\"/AppxBlockMap.xml\" ContentType=\"application/vnd.ms-appx.blockmap+xml\"/>"
    "<Override PartName=\"/AppxSignature.p7x\" ContentType=\"application/vnd.ms-appx.signature\"/></Types>";
static const CHAR Manifest[] =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n"
    "<Package xmlns=\"http://schemas.microsoft.com/appx/manifest/foundation/windows10\""
    " xmlns:uap=\"http://schemas.microsoft.com/appx/manifest/uap/windows10\""
    " xmlns:rescap=\"http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities\">"
    "<Identity Name=\"%ls\" Publisher=\"%ls\" Version=\"%ls\" ProcessorArchitecture=\"%ls\"/>"
    "<Properties><DisplayName>Signed</DisplayName><PublisherDisplayName>LiberNT</PublisherDisplayName><Logo>logo.png</Logo></Properties>"
    "<Resources><Resource Language=\"en-us\"/></Resources>"
    "<Dependencies><TargetDeviceFamily Name=\"Windows.Desktop\" MinVersion=\"10.0.17763.0\" MaxVersionTested=\"10.0.26100.0\"/>%s</Dependencies>"
    "<Capabilities><rescap:Capability Name=\"runFullTrust\"/></Capabilities>"
    "<Applications><Application Id=\"App\" Executable=\"app.exe\" EntryPoint=\"Windows.FullTrustApplication\">"
    "<uap:VisualElements DisplayName=\"Signed\" Description=\"Signed\" BackgroundColor=\"transparent\""
    " Square150x150Logo=\"logo.png\" Square44x44Logo=\"logo.png\"/></Application></Applications></Package>";
static const CHAR BundleManifest[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n"
    "<Bundle xmlns=\"http://schemas.microsoft.com/appx/2013/bundle\" SchemaVersion=\"4.0\">"
    "<Identity Name=\"" "%ls" "\" Publisher=\"%ls\" Version=\"%ls\"/><Packages>"
    "<Package Type=\"application\" Version=\"%ls\" Architecture=\"%ls\" FileName=\"inner.msix\" Offset=\"40\" Size=\"%lu\">"
    "<Resources><Resource Language=\"en-us\"/></Resources></Package></Packages></Bundle>";

static VOID
HashData(_In_reads_bytes_(Size) const void *Data, _In_ DWORD Size, _Out_writes_bytes_(HASH_SIZE) PBYTE Hash)
{
    DWORD HashSize = HASH_SIZE;
    HCRYPTHASH Handle;

    if (!CryptCreateHash(Provider, CALG_SHA_256, 0, 0, &Handle))
    {
        ok(FALSE, "CryptCreateHash failed with %#lx\n", GetLastError());
        return;
    }
    ok(CryptHashData(Handle, Data, Size, 0) && CryptGetHashParam(Handle, HP_HASHVAL, Hash, &HashSize, 0),
       "Hashing failed with %#lx\n", GetLastError());
    CryptDestroyHash(Handle);
}

static VOID
Append(_Inout_ PBYTE Buffer, _Inout_ PDWORD Position, _In_ ULONGLONG Value, _In_ DWORD Size)
{
    for (; Size; Size--, Value >>= 8)
        Buffer[(*Position)++] = (BYTE)Value;
}

static VOID
AddEntry(_Inout_ PACKAGE *Package, _In_ PCSTR Name, _In_reads_bytes_(Size) const void *Data, _In_ DWORD Size)
{
    const DWORD NameSize = (DWORD)strlen(Name), Offset = Package->Size, Crc = RtlComputeCrc32(0, Data, Size);
    const BOOL Last = *Name == '[' || !strcmp(Name, "AppxSignature.p7x");
    const DWORD Version = Last ? 20 : 45, Flags = Last ? 0 : 8;

    if (Package->Size + NameSize + Size + 100 > sizeof(Package->Data) ||
        Package->DirectorySize + NameSize + 46 + TAIL_SIZE > sizeof(Package->Directory))
    {
        ok(FALSE, "The package is too large\n");
        return;
    }
    Append(Package->Data, &Package->Size, 0x04034B50, 4);
    Append(Package->Data, &Package->Size, Version, 2);
    Append(Package->Data, &Package->Size, Flags, 4);
    Append(Package->Data, &Package->Size, 0x5D9C0000, 4);
    Append(Package->Data, &Package->Size, Last ? Crc : 0, 4);
    Append(Package->Data, &Package->Size, Last ? Size : 0, 4);
    Append(Package->Data, &Package->Size, Last ? Size : 0, 4);
    Append(Package->Data, &Package->Size, NameSize, 4);
    memcpy(Package->Data + Package->Size, Name, NameSize);
    memcpy(Package->Data + Package->Size + NameSize, Data, Size);
    Package->Size += NameSize + Size;
    if (!Last)
    {
        Append(Package->Data, &Package->Size, 0x08074B50, 4);
        Append(Package->Data, &Package->Size, Crc, 4);
        Append(Package->Data, &Package->Size, Size, 8);
        Append(Package->Data, &Package->Size, Size, 8);
    }

    Append(Package->Directory, &Package->DirectorySize, 0x02014B50, 4);
    Append(Package->Directory, &Package->DirectorySize, 45, 2);
    Append(Package->Directory, &Package->DirectorySize, Version, 2);
    Append(Package->Directory, &Package->DirectorySize, Flags, 4);
    Append(Package->Directory, &Package->DirectorySize, 0x5D9C0000, 4);
    Append(Package->Directory, &Package->DirectorySize, Crc, 4);
    Append(Package->Directory, &Package->DirectorySize, Size, 4);
    Append(Package->Directory, &Package->DirectorySize, Size, 4);
    Append(Package->Directory, &Package->DirectorySize, NameSize, 4);
    Append(Package->Directory, &Package->DirectorySize, 0, 8);
    Append(Package->Directory, &Package->DirectorySize, 0, 2);
    Append(Package->Directory, &Package->DirectorySize, Offset, 4);
    memcpy(Package->Directory + Package->DirectorySize, Name, NameSize);
    Package->DirectorySize += NameSize;
    Package->Count++;
}

static DWORD
GetEnd(_In_ const PACKAGE *Package, _Out_writes_bytes_(sizeof(Package->Directory)) PBYTE End)
{
    DWORD Position = Package->DirectorySize;

    memcpy(End, Package->Directory, Package->DirectorySize);
    Append(End, &Position, 0x06064B50, 4);
    Append(End, &Position, 44, 8);
    Append(End, &Position, 45 | 45 << 16, 4);
    Append(End, &Position, 0, 8);
    Append(End, &Position, Package->Count, 8);
    Append(End, &Position, Package->Count, 8);
    Append(End, &Position, Package->DirectorySize, 8);
    Append(End, &Position, Package->Size, 8);
    Append(End, &Position, 0x07064B50, 4);
    Append(End, &Position, 0, 4);
    Append(End, &Position, Package->Size + Package->DirectorySize, 8);
    Append(End, &Position, 1, 4);
    Append(End, &Position, 0x06054B50, 4);
    Append(End, &Position, 0, 4);
    Append(End, &Position, ~0ULL, 8);
    Append(End, &Position, ~0ULL, 4);
    Append(End, &Position, 0, 2);
    return Position;
}

static VOID
AddFile(_Inout_ PACKAGE *Package, _In_ PCSTR Name, _In_opt_ PCSTR EntryName, _In_ const void *Data, _In_ DWORD Size, _In_ BOOL WrongHash)
{
    CHAR Text[64], File[256];
    DWORD Length = ARRAYSIZE(Text);
    BYTE Hash[HASH_SIZE] = { 0 };

    if (!EntryName)
        EntryName = Name;
    HashData(Data, Size, Hash);
    Hash[0] ^= WrongHash;
    CryptBinaryToStringA(Hash, sizeof(Hash), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, Text, &Length);
    StringCchPrintfA(File, ARRAYSIZE(File), "<File Name=\"%s\" Size=\"%lu\" LfhSize=\"%lu\"><Block Hash=\"%s\"/></File>",
                     Name, Size, (DWORD)(30 + strlen(EntryName)), Text);
    /* An empty name leaves the file out of the block map */
    if (*Name)
        StringCchCatA(Package->BlockMap, ARRAYSIZE(Package->BlockMap), File);
    AddEntry(Package, EntryName, Data, Size);
}

static BOOL
SignDigest(_In_ const GUID *Subject, _In_reads_bytes_(DigestSize) PBYTE Digest, _In_ DWORD DigestSize, _In_ UINT Signer,
           _Out_writes_bytes_to_(*Size, *Size) PBYTE Message, _Inout_ PDWORD Size)
{
    BYTE SipInfo[] =
    {
        0x30, 0x27, 0x02, 0x04, 0x01, 0x01, 0x00, 0x00, 0x04, 0x10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x02, 0x01, 0x00, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00
    };
    static const BYTE OpusInfo[] = { 0x30, 0x00 };
    PCCERT_CONTEXT Certificate = Certificates[Signer];
    CMSG_SIGNER_ENCODE_INFO SignerInfo = { sizeof(SignerInfo) };
    CMSG_SIGNED_ENCODE_INFO SignedInfo = { sizeof(SignedInfo) };
    CRYPT_ATTR_BLOB OpusBlob = { sizeof(OpusInfo), (PBYTE)OpusInfo };
    CRYPT_ATTRIBUTE Attribute = { (PSTR)SPC_SP_OPUS_INFO_OBJID, 1, &OpusBlob };
    CERT_BLOB CertificateBlob = { Certificate->cbCertEncoded, Certificate->pbCertEncoded };
    SIP_INDIRECT_DATA Indirect = { { 0 } };
    BYTE Content[1024];
    DWORD ContentSize = sizeof(Content);
    HCRYPTMSG Handle;
    BOOL Success;

    memcpy(SipInfo + 10, Subject, sizeof(*Subject));
    Indirect.Data.pszObjId = (PSTR)SPC_SIPINFO_OBJID;
    Indirect.Data.Value.cbData = sizeof(SipInfo);
    Indirect.Data.Value.pbData = SipInfo;
    Indirect.DigestAlgorithm.pszObjId = (PSTR)szOID_NIST_sha256;
    Indirect.Digest.cbData = DigestSize;
    Indirect.Digest.pbData = Digest;
    if (!CryptEncodeObject(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, SPC_INDIRECT_DATA_OBJID, &Indirect, Content, &ContentSize))
        return FALSE;

    SignerInfo.pCertInfo = Certificate->pCertInfo;
    SignerInfo.hCryptProv = Provider;
    SignerInfo.dwKeySpec = AT_SIGNATURE;
    SignerInfo.HashAlgorithm.pszObjId = (PSTR)szOID_NIST_sha256;
    SignerInfo.cAuthAttr = 1;
    SignerInfo.rgAuthAttr = &Attribute;
    SignedInfo.cSigners = 1;
    SignedInfo.rgSigners = &SignerInfo;
    SignedInfo.cCertEncoded = 1;
    SignedInfo.rgCertEncoded = &CertificateBlob;
    Handle = CryptMsgOpenToEncode(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, 0, CMSG_SIGNED, &SignedInfo,
                                  (PSTR)SPC_INDIRECT_DATA_OBJID, NULL);
    if (!Handle)
        return FALSE;
    Success = CryptMsgUpdate(Handle, Content, ContentSize, TRUE) && CryptMsgGetParam(Handle, CMSG_CONTENT_PARAM, 0, Message, Size);
    CryptMsgClose(Handle);
    return Success;
}

static VOID
StartPackage(_Out_ PACKAGE *Package)
{
    ZeroMemory(Package, sizeof(*Package));
    StringCchCopyA(Package->BlockMap, ARRAYSIZE(Package->BlockMap),
                   "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\"?>\r\n"
                   "<BlockMap xmlns=\"http://schemas.microsoft.com/appx/2010/blockmap\" "
                   "HashMethod=\"http://www.w3.org/2001/04/xmlenc#sha256\">");
}

static VOID
FinishPackage(_Inout_ PACKAGE *Package, _In_ BOOL Bundle, _In_ UINT Signer, _In_ CHANGE Change)
{
    BYTE End[sizeof(Package->Directory)], Digest[TAG_SIZE + 4 * (TAG_SIZE + HASH_SIZE)] = "APPX", Message[4 + 4096] = "PKCX";
    DWORD EndSize, MessageSize = sizeof(Message) - 4;
    CHAR Text[ARRAYSIZE(Types) + 32];
    BOOL Success;

    StringCchCatA(Package->BlockMap, ARRAYSIZE(Package->BlockMap), "</BlockMap>");
    StringCchPrintfA(Text, ARRAYSIZE(Text), Types, Bundle ? "bundlemanifest" : "manifest");
    AddEntry(Package, "AppxBlockMap.xml", Package->BlockMap, (DWORD)strlen(Package->BlockMap));
    AddEntry(Package, "[Content_Types].xml", Text, (DWORD)strlen(Text));

    if (Change != CHANGE_NOT_SIGNED)
    {
        EndSize = GetEnd(Package, End);
        memcpy(Digest + 4, "AXPC", 4);
        HashData(Package->Data, Package->Size, Digest + 8);
        memcpy(Digest + 40, "AXCD", 4);
        HashData(End, EndSize, Digest + 44);
        memcpy(Digest + 76, "AXCT", 4);
        HashData(Text, (DWORD)strlen(Text), Digest + 80);
        memcpy(Digest + 112, "AXBM", 4);
        HashData(Package->BlockMap, (DWORD)strlen(Package->BlockMap), Digest + 116);
        if (Change == CHANGE_BLOCK_MAP_DIGEST)
            Digest[116] ^= 1;
        Success = SignDigest(Bundle ? &BundleSubject : &PackageSubject, Digest, sizeof(Digest), Signer, Message + 4, &MessageSize);
        ok(Success, "The package was not signed, error %#lx\n", GetLastError());
        AddEntry(Package, "AppxSignature.p7x", Message, 4 + MessageSize);
        /* The contents of the first file, and the time of its record */
        if (Change == CHANGE_CONTENTS)
            Package->Data[30 + strlen("logo.png")] ^= 1;
        if (Change == CHANGE_DIRECTORY)
            Package->Directory[12] ^= 1;
    }
    EndSize = GetEnd(Package, End);
    ok(Package->Size + EndSize <= sizeof(Package->Data), "The package is too large\n");
    memcpy(Package->Data + Package->Size, End, EndSize);
    Package->Size += EndSize;
}

static VOID
BuildPackage(_Out_ PACKAGE *Package, _In_ const RECIPE *Recipe)
{
    PCSTR Text = Recipe->Text ? Recipe->Text : "text";
    CHAR Xml[ARRAYSIZE(Manifest) + 512];

    StringCchPrintfA(Xml, ARRAYSIZE(Xml), Manifest, PACKAGE_NAME, Recipe->Publisher, Recipe->Version, Recipe->Architecture,
                     Recipe->Dependency ? Recipe->Dependency : "");
    StartPackage(Package);
    AddFile(Package, "logo.png", NULL, "logo", 4, Recipe->Change == CHANGE_BLOCK_HASH);
    AddFile(Package, "app.exe", NULL, "not a program", 13, FALSE);
    AddFile(Package, "data\\two words.txt", "data/two%20words.txt", Text, (DWORD)strlen(Text), FALSE);
    if (Recipe->ExtraName)
        AddFile(Package, Recipe->ExtraName, Recipe->ExtraEntry, "extra", 5, FALSE);
    AddFile(Package, "AppxManifest.xml", NULL, Xml, (DWORD)strlen(Xml), FALSE);
    FinishPackage(Package, FALSE, Recipe->Signer, Recipe->Change);
}

static BOOL
WritePackage(_In_ PCWSTR Name, _In_ const PACKAGE *Package, _Out_writes_(MAX_PATH) PWSTR Path)
{
    DWORD Written = 0;
    HANDLE File;

    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", TempDir, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File != INVALID_HANDLE_VALUE)
    {
        WriteFile(File, Package->Data, Package->Size, &Written, NULL);
        CloseHandle(File);
    }
    ok(Written == Package->Size, "%ls was not written, error %lu\n", Path, GetLastError());
    return Written == Package->Size;
}

static HRESULT
FinishOperation(_In_ IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *Operation, _Out_ HRESULT *Detail)
{
    IDeploymentResult *Result = NULL;
    HSTRING Text = NULL;
    AsyncStatus Status;
    HRESULT Error;

    *Detail = E_UNEXPECTED;
    Status = WaitAsync((IUnknown *)Operation, 60000, &Error);
    IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_GetResults(Operation, &Result);
    ok(Result != NULL, "There is no result, status %d\n", Status);
    if (Result)
    {
        IDeploymentResult_get_ExtendedErrorCode(Result, Detail);
        IDeploymentResult_get_ErrorText(Result, &Text);
        ok(SUCCEEDED(Error) == (WindowsGetStringLen(Text) == 0), "The text is %ls for %#lx\n", WindowsGetStringRawBuffer(Text, NULL), Error);
        WindowsDeleteString(Text);
        IDeploymentResult_Release(Result);
    }
    IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_Release(Operation);
    return Error;
}

static HRESULT
AddPackage(_In_ IPackageManager *Manager, _In_ PCWSTR Path, _Out_ HRESULT *Detail)
{
    IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *Operation = NULL;
    IUriRuntimeClassFactory *Factory;
    IUriRuntimeClass *Uri = NULL;
    HSTRING String;
    HANDLE Reader;
    HRESULT hr;

    *Detail = E_UNEXPECTED;
    hr = GetFactory(L"Windows.Foundation.Uri", &IID_IUriRuntimeClassFactory, (void **)&Factory);
    if (FAILED(hr))
        return hr;
    String = CreateHString(Path);
    hr = IUriRuntimeClassFactory_CreateUri(Factory, String, &Uri);
    WindowsDeleteString(String);
    IUriRuntimeClassFactory_Release(Factory);
    if (FAILED(hr))
        return hr;
    /* An installer that checked the file keeps it open like this */
    Reader = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(Reader != INVALID_HANDLE_VALUE, "%ls did not open, error %lu\n", Path, GetLastError());
    hr = IPackageManager_AddPackageAsync(Manager, Uri, NULL, DeploymentOptions_None, &Operation);
    ok(hr == S_OK && Operation, "AddPackageAsync returned %#lx\n", hr);
    if (SUCCEEDED(hr) && Operation)
        hr = FinishOperation(Operation, Detail);
    CloseHandle(Reader);
    IUriRuntimeClass_Release(Uri);
    return hr;
}

static HRESULT
RemovePackage(_In_ IPackageManager *Manager, _In_ PCWSTR FullName, _Out_ HRESULT *Detail)
{
    IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *Operation = NULL;
    HSTRING Name = CreateHString(FullName);
    HRESULT hr;

    *Detail = E_UNEXPECTED;
    hr = IPackageManager_RemovePackageAsync(Manager, Name, &Operation);
    WindowsDeleteString(Name);
    ok(hr == S_OK && Operation, "RemovePackageAsync returned %#lx\n", hr);
    return SUCCEEDED(hr) && Operation ? FinishOperation(Operation, Detail) : hr;
}

/* Lists the versions the user has, and can remove them */
static VOID
ListVersions(_In_ IPackageManager *Manager, _In_ BOOL Remove, _Out_writes_(256) PWSTR Versions, _Out_writes_(256) PWSTR FullName)
{
    IIterable_Package *Packages = NULL;
    IIterator_Package *Iterator = NULL;
    boolean Has = FALSE, Development;
    PackageSignatureKind Kind;
    IPackageId *Id;
    IPackage *Package;
    IPackage2 *Package2;
    IPackage4 *Package4;
    HSTRING Name, Publisher, Text;
    HRESULT hr, Detail;

    Versions[0] = FullName[0] = UNICODE_NULL;
    Name = CreateHString(PACKAGE_NAME);
    Publisher = CreateHString(PUBLISHER);
    hr = IPackageManager_FindPackagesByUserSecurityIdNamePublisher(Manager, NULL, Name, Publisher, &Packages);
    ok(hr == S_OK, "FindPackagesByUserSecurityIdNamePublisher returned %#lx\n", hr);
    WindowsDeleteString(Name);
    WindowsDeleteString(Publisher);
    if (FAILED(hr))
        return;
    IIterable_Package_First(Packages, &Iterator);
    for (IIterator_Package_get_HasCurrent(Iterator, &Has); Has; IIterator_Package_MoveNext(Iterator, &Has))
    {
        IIterator_Package_get_Current(Iterator, &Package);
        IPackage_get_Id(Package, &Id);
        IPackageId_get_FullName(Id, &Text);
        StringCchCopyW(FullName, 256, WindowsGetStringRawBuffer(Text, NULL));
        StringCchCatNW(Versions, 256, wcschr(FullName, L'_') + 1, 1);
        WindowsDeleteString(Text);
        IPackageId_Release(Id);

        Kind = PackageSignatureKind_System;
        hr = IPackage_QueryInterface(Package, &IID_IPackage4, (void **)&Package4);
        if (SUCCEEDED(hr))
        {
            hr = IPackage4_get_SignatureKind(Package4, &Kind);
            IPackage4_Release(Package4);
        }
        ok(hr == S_OK && Kind == PackageSignatureKind_Developer, "SignatureKind is %d, hr %#lx\n", Kind, hr);
        Development = TRUE;
        hr = IPackage_QueryInterface(Package, &IID_IPackage2, (void **)&Package2);
        if (SUCCEEDED(hr))
        {
            hr = IPackage2_get_IsDevelopmentMode(Package2, &Development);
            IPackage2_Release(Package2);
        }
        ok(hr == S_OK && !Development, "IsDevelopmentMode is %d, hr %#lx\n", Development, hr);
        IPackage_Release(Package);
        if (Remove)
        {
            hr = RemovePackage(Manager, FullName, &Detail);
            ok(hr == S_OK, "Removing %ls returned %#lx, %#lx\n", FullName, hr, Detail);
        }
    }
    IIterator_Package_Release(Iterator);
    IIterable_Package_Release(Packages);
}

static VOID
CheckVersions(_In_ IPackageManager *Manager, _In_ PCWSTR Expected)
{
    WCHAR Versions[256], FullName[256];

    ListVersions(Manager, FALSE, Versions, FullName);
    ok(!wcscmp(Versions, Expected), "The user has the versions '%ls', expected '%ls'\n", Versions, Expected);
}

static DWORD
FileSize(_In_ PCWSTR Folder, _In_ PCWSTR Name)
{
    WIN32_FILE_ATTRIBUTE_DATA Data;
    WCHAR Path[MAX_PATH];

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Folder, Name);
    return GetFileAttributesExW(Path, GetFileExInfoStandard, &Data) ? Data.nFileSizeLow : INVALID_FILE_SIZE;
}

static VOID
TestVersions(_In_ IPackageManager *Manager)
{
    static const RECIPE First = { L"1.0.0.0", L"neutral", PUBLISHER };
    static const RECIPE FirstChanged = { L"1.0.0.0", L"neutral", PUBLISHER, .Text = "other text" };
    static const RECIPE Second = { L"2.0.0.0", L"neutral", PUBLISHER, .Text = "a longer text" };
    WCHAR Path[MAX_PATH], Versions[256], FullName[256], Folder[MAX_PATH], NewFolder[MAX_PATH], Expected[MAX_PATH];
    UINT32 Length = ARRAYSIZE(Folder);
    HRESULT hr, Detail;
    PACKAGE Package;
    LONG Error;

    BuildPackage(&Package, &First);
    if (!WritePackage(L"a.msix", &Package, Path))
        return;
    hr = AddPackage(Manager, Path, &Detail);
    ok(hr == S_OK && Detail == S_OK, "The first installation returned %#lx, %#lx\n", hr, Detail);
    if (FAILED(hr))
        return;
    ok(DeleteFileW(Path), "The package file is still in use, error %lu\n", GetLastError());
    ListVersions(Manager, FALSE, Versions, FullName);
    ok(!wcscmp(Versions, L"1"), "The user has the versions '%ls'\n", Versions);
    Folder[0] = UNICODE_NULL;
    Error = GetPackagePathByFullName(FullName, &Length, Folder);
    ExpandEnvironmentStringsW(L"%ProgramW6432%\\WindowsApps\\", Expected, ARRAYSIZE(Expected));
    StringCchCatW(Expected, ARRAYSIZE(Expected), FullName);
    ok(Error == ERROR_SUCCESS && !_wcsicmp(Folder, Expected), "The folder is %ls, error %ld, expected %ls\n", Folder, Error, Expected);
    ok(FileSize(Folder, L"logo.png") == 4, "logo.png is wrong\n");
    ok(FileSize(Folder, L"data\\two words.txt") == 4, "two words.txt is wrong\n");
    ok(FileSize(Folder, L"AppxManifest.xml") != INVALID_FILE_SIZE, "There is no manifest\n");
    ok(FileSize(Folder, L"AppxBlockMap.xml") != INVALID_FILE_SIZE, "There is no block map\n");
    ok(FileSize(Folder, L"AppxSignature.p7x") != INVALID_FILE_SIZE, "There is no signature\n");
    ok(FileSize(Folder, L"[Content_Types].xml") == INVALID_FILE_SIZE, "The content types are there\n");

    WritePackage(L"a.msix", &Package, Path);
    hr = AddPackage(Manager, Path, &Detail);
    ok(hr == S_OK && Detail == S_OK, "The same package returned %#lx, %#lx\n", hr, Detail);

    BuildPackage(&Package, &FirstChanged);
    WritePackage(L"b.msix", &Package, Path);
    hr = AddPackage(Manager, Path, &Detail);
    ok(hr == HRESULT_FROM_WIN32(ERROR_PACKAGE_ALREADY_EXISTS) && Detail == hr, "Other contents returned %#lx, %#lx\n", hr, Detail);
    ok(FileSize(Folder, L"data\\two words.txt") == 4, "two words.txt changed\n");
    CheckVersions(Manager, L"1");

    BuildPackage(&Package, &Second);
    WritePackage(L"b.msix", &Package, Path);
    hr = AddPackage(Manager, Path, &Detail);
    ok(hr == S_OK && Detail == S_OK, "The update returned %#lx, %#lx\n", hr, Detail);
    ListVersions(Manager, FALSE, Versions, FullName);
    ok(!wcscmp(Versions, L"2"), "The user has the versions '%ls'\n", Versions);
    Length = ARRAYSIZE(NewFolder);
    NewFolder[0] = UNICODE_NULL;
    GetPackagePathByFullName(FullName, &Length, NewFolder);
    ok(FileSize(NewFolder, L"data\\two words.txt") == 13, "two words.txt was not updated\n");
    ok(FileSize(Folder, L"logo.png") == INVALID_FILE_SIZE, "The files of the first version are still there\n");

    BuildPackage(&Package, &First);
    WritePackage(L"a.msix", &Package, Path);
    hr = AddPackage(Manager, Path, &Detail);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INSTALL_PACKAGE_DOWNGRADE) && Detail == hr, "The older version returned %#lx, %#lx\n", hr, Detail);
    CheckVersions(Manager, L"2");

    hr = RemovePackage(Manager, FullName, &Detail);
    ok(hr == S_OK && Detail == S_OK, "The removal returned %#lx, %#lx\n", hr, Detail);
    CheckVersions(Manager, L"");
    ok(FileSize(NewFolder, L"logo.png") == INVALID_FILE_SIZE, "The files are still there\n");
    hr = RemovePackage(Manager, FullName, &Detail);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INSTALL_PACKAGE_NOT_FOUND) && Detail == hr, "The second removal returned %#lx, %#lx\n", hr, Detail);
}

/* Opens a file of a package again by its number, so that its folder can still be renamed */
static HANDLE
OpenByNumber(_In_ PCWSTR Folder, _In_ PCWSTR Name)
{
    FILE_ID_DESCRIPTOR Number = { sizeof(Number), FileIdType };
    BY_HANDLE_FILE_INFORMATION Information;
    HANDLE File, Again = INVALID_HANDLE_VALUE;
    WCHAR Path[MAX_PATH];

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Folder, Name);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (File != INVALID_HANDLE_VALUE && GetFileInformationByHandle(File, &Information))
    {
        Number.FileId.LowPart = Information.nFileIndexLow;
        Number.FileId.HighPart = Information.nFileIndexHigh;
        Again = OpenFileById(File, &Number, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, FILE_FLAG_OVERLAPPED);
    }
    ok(Again != INVALID_HANDLE_VALUE, "Opening %ls by its number failed, error %lu\n", Path, GetLastError());
    CloseHandle(File);
    return Again;
}

static VOID
InstallAndFind(_In_ IPackageManager *Manager, _In_ PCWSTR Path, _Out_writes_(256) PWSTR FullName, _Out_writes_(MAX_PATH) PWSTR Folder)
{
    UINT32 Length = MAX_PATH;
    WCHAR Versions[256];
    HRESULT hr, Detail;

    hr = AddPackage(Manager, Path, &Detail);
    ok(hr == S_OK && Detail == S_OK, "The installation returned %#lx, %#lx\n", hr, Detail);
    ListVersions(Manager, FALSE, Versions, FullName);
    Folder[0] = UNICODE_NULL;
    GetPackagePathByFullName(FullName, &Length, Folder);
}

static VOID
RemoveNamed(_In_ IPackageManager *Manager, _In_ PCWSTR FullName)
{
    HRESULT hr, Detail;

    hr = RemovePackage(Manager, FullName, &Detail);
    ok(hr == S_OK && Detail == S_OK, "The removal returned %#lx, %#lx\n", hr, Detail);
}

#define OTHER_ACCOUNT L"LntSignedTest"
#define OTHER_PASSWORD L"Signed-Pack4ge!"

/* Runs as another account, with the package and the output in the folder */
static VOID
InstallAsOther(_In_ IPackageManager *Manager, _In_ PCSTR Shared)
{
    WCHAR Path[MAX_PATH], FullName[256], Folder[MAX_PATH];
    CHAR Output[MAX_PATH];

    StringCchPrintfA(Output, ARRAYSIZE(Output), "%s\\other.txt", Shared);
    ok(freopen(Output, "w", stdout) != NULL, "Redirecting the output to %s failed\n", Output);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%S\\a.msix", Shared);
    CheckVersions(Manager, L"");
    InstallAndFind(Manager, Path, FullName, Folder);
    CheckVersions(Manager, L"1");
    ok(FileSize(Folder, L"data\\two words.txt") == 4, "The package of the other account lacks a file\n");
    RemoveNamed(Manager, FullName);
    CheckVersions(Manager, L"");
    fflush(stdout);
}

static VOID
TestOtherAccount(_In_ PCWSTR Package)
{
    static const PCWSTR Files[] = { L"a.msix", L"test.exe", L"other.txt" };
    USER_INFO_1 User = { OTHER_ACCOUNT, OTHER_PASSWORD, 0, USER_PRIV_USER, NULL, NULL, UF_SCRIPT, NULL };
    WCHAR Shared[MAX_PATH], Path[MAX_PATH], Test[MAX_PATH], CommandLine[2 * MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    NET_API_STATUS Status;
    CHAR Line[1024];
    ULONG Index;
    FILE *Output;
    BOOL Ret;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%%ProgramData%%\\libernt-signed-%lu", GetCurrentProcessId());
    ExpandEnvironmentStringsW(Path, Shared, ARRAYSIZE(Shared));
    ok(CreateDirectoryW(Shared, NULL), "Creating %ls failed, error %lu\n", Shared, GetLastError());
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\a.msix", Shared);
    ok(CopyFileW(Package, Path, TRUE), "Copying the package failed, error %lu\n", GetLastError());
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    StringCchPrintfW(Test, ARRAYSIZE(Test), L"%s\\test.exe", Shared);
    ok(CopyFileW(Path, Test, TRUE), "Copying the test failed, error %lu\n", GetLastError());

    Status = NetUserAdd(NULL, 1, (BYTE *)&User, NULL);
    ok(Status == NERR_Success, "NetUserAdd returned %lu\n", Status);
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" SignedPackage other \"%s\"", Test, Shared);
    Ret = CreateProcessWithLogonW(OTHER_ACCOUNT, L".", OTHER_PASSWORD, LOGON_WITH_PROFILE, NULL, CommandLine, 0, NULL, Shared,
                                  &Startup, &Process);
    ok(Ret, "CreateProcessWithLogonW failed, error %lu\n", GetLastError());
    if (Ret)
    {
        winetest_wait_child_process(Process.hProcess);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\other.txt", Shared);
    Output = _wfopen(Path, L"r");
    ok(Output != NULL, "The other account left no output\n");
    if (Output)
    {
        while (fgets(Line, sizeof(Line), Output))
            printf("other account: %s", Line);
        fclose(Output);
    }
    NetUserDel(NULL, OTHER_ACCOUNT);
    for (Index = 0; Index < ARRAYSIZE(Files); Index++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Shared, Files[Index]);
        DeleteFileW(Path);
    }
    ok(RemoveDirectoryW(Shared), "Removing %ls failed, error %lu\n", Shared, GetLastError());
}

/* A user who keeps a file of a package open must not hold up its installation or the deletion of other packages */
static VOID
TestOpenFiles(_In_ IPackageManager *Manager)
{
    static const RECIPE First = { L"1.0.0.0", L"neutral", PUBLISHER };
    static const RECIPE Second = { L"2.0.0.0", L"neutral", PUBLISHER };
    REQUEST_OPLOCK_INPUT_BUFFER Input = { REQUEST_OPLOCK_CURRENT_VERSION, sizeof(Input),
                                          OPLOCK_LEVEL_CACHE_READ | OPLOCK_LEVEL_CACHE_HANDLE, REQUEST_OPLOCK_INPUT_FLAG_REQUEST };
    WCHAR Paths[2][MAX_PATH], FullName[256], Folder[MAX_PATH], Path[MAX_PATH];
    REQUEST_OPLOCK_OUTPUT_BUFFER Output;
    OVERLAPPED Broken[2] = { { 0 } };
    HANDLE Files[2];
    PACKAGE Package;
    DWORD Size;
    UINT Index;
    BOOL Ret;

    BuildPackage(&Package, &First);
    Ret = WritePackage(L"a.msix", &Package, Paths[0]);
    BuildPackage(&Package, &Second);
    if (!WritePackage(L"b.msix", &Package, Paths[1]) || !Ret)
        return;

    InstallAndFind(Manager, Paths[0], FullName, Folder);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\logo.png", Folder);
    Files[0] = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(Files[0] != INVALID_HANDLE_VALUE, "Opening %ls failed, error %lu\n", Path, GetLastError());
    RemoveNamed(Manager, FullName);
    CheckVersions(Manager, L"");
    /* Windows 11 can move the folder away nevertheless */
    ok(!is_reactos() || FileSize(Folder, L"logo.png") != INVALID_FILE_SIZE, "The open file did not keep the folder\n");
    TestOtherAccount(Paths[0]);
    InstallAndFind(Manager, Paths[0], FullName, Folder);
    CheckVersions(Manager, L"1");
    ok(FileSize(Folder, L"data\\two words.txt") == 4, "The package that was installed again lacks a file\n");
    CloseHandle(Files[0]);
    RemoveNamed(Manager, FullName);
    ok(FileSize(Folder, L"logo.png") == INVALID_FILE_SIZE, "The files are still there\n");

    /* The oplock of the first package is never answered, the one of the second tells that its deletion came.
       Windows 11 deletes the files at a time of its own. */
    for (Index = 0; Index < ARRAYSIZE(Files); Index++)
    {
        InstallAndFind(Manager, Paths[Index], FullName, Folder);
        Files[Index] = OpenByNumber(Folder, L"logo.png");
        Broken[Index].hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        Ret = DeviceIoControl(Files[Index], FSCTL_REQUEST_OPLOCK, &Input, sizeof(Input), &Output, sizeof(Output), &Size, &Broken[Index]);
        ok(!Ret && GetLastError() == ERROR_IO_PENDING, "The oplock returned %d, error %lu\n", Ret, GetLastError());
        RemoveNamed(Manager, FullName);
        ok(!is_reactos() || WaitForSingleObject(Broken[Index].hEvent, 10000) == WAIT_OBJECT_0,
           "The deletion did not come to package %u\n", Index + 1);
    }
    for (Index = 0; Index < ARRAYSIZE(Files); Index++)
    {
        CloseHandle(Files[Index]);
        ok(WaitForSingleObject(Broken[Index].hEvent, 10000) == WAIT_OBJECT_0, "Oplock %u did not end\n", Index + 1);
        CloseHandle(Broken[Index].hEvent);
    }
}

#define WIN32_HR(Error) ((HRESULT)(0x80070000 | (Error)))
#define OPEN_FAILED WIN32_HR(ERROR_INSTALL_OPEN_PACKAGE_FAILED)
#define V1 L"1.0.0.0", L"neutral"

static VOID
TestRefusals(_In_ IPackageManager *Manager)
{
    static const struct
    {
        PCSTR Name;
        RECIPE Recipe;
        HRESULT Error;
        HRESULT Detail;
    } Cases[] =
    {
        { "not signed", { V1, PUBLISHER, .Change = CHANGE_NOT_SIGNED }, TRUST_E_NOSIGNATURE, TRUST_E_NOSIGNATURE },
        { "signed by another", { V1, PUBLISHER, .Signer = 1 }, OPEN_FAILED, WIN32_HR(ERROR_BAD_FORMAT) },
        { "publisher in other case", { V1, L"CN=LIBERNT SignedPackage" }, OPEN_FAILED, WIN32_HR(ERROR_BAD_FORMAT) },
        { "changed contents", { V1, PUBLISHER, .Change = CHANGE_CONTENTS }, APPX_E_BLOCK_HASH_INVALID, APPX_E_BLOCK_HASH_INVALID },
        { "wrong block hash", { V1, PUBLISHER, .Change = CHANGE_BLOCK_HASH }, APPX_E_BLOCK_HASH_INVALID, APPX_E_BLOCK_HASH_INVALID },
        { "changed directory", { V1, PUBLISHER, .Change = CHANGE_DIRECTORY }, OPEN_FAILED, TRUST_E_BAD_DIGEST },
        { "wrong block map digest", { V1, PUBLISHER, .Change = CHANGE_BLOCK_MAP_DIGEST }, OPEN_FAILED, TRUST_E_BAD_DIGEST },
        { "parent folder", { V1, PUBLISHER, NULL, "..\\evil.txt", "../evil.txt" }, APPX_E_INVALID_BLOCKMAP, APPX_E_INVALID_BLOCKMAP },
        { "parent folder below", { V1, PUBLISHER, NULL, "data\\..\\..\\evil.txt", "data/../../evil.txt" }, APPX_E_INVALID_BLOCKMAP, APPX_E_INVALID_BLOCKMAP },
        { "drive", { V1, PUBLISHER, NULL, "C:\\evil.txt", "C:/evil.txt" }, APPX_E_INVALID_BLOCKMAP, APPX_E_INVALID_BLOCKMAP },
        { "root", { V1, PUBLISHER, NULL, "\\evil.txt", "/evil.txt" }, APPX_E_INVALID_BLOCKMAP, APPX_E_INVALID_BLOCKMAP },
        { "stream", { V1, PUBLISHER, NULL, "logo.png:evil.txt", "logo.png:evil.txt" }, APPX_E_INVALID_BLOCKMAP, APPX_E_INVALID_BLOCKMAP },
        { "device", { V1, PUBLISHER, NULL, "CON", "CON" }, APPX_E_INVALID_BLOCKMAP, APPX_E_INVALID_BLOCKMAP },
        { "not in the block map", { V1, PUBLISHER, NULL, "", "evil.txt" }, APPX_E_INVALID_BLOCKMAP, APPX_E_INVALID_BLOCKMAP },
        { "name twice", { V1, PUBLISHER, NULL, "LOGO.png", "LOGO.png" }, OPEN_FAILED, WIN32_HR(ERROR_INVALID_DATA) },
        { "other architecture", { L"1.0.0.0", L"arm", PUBLISHER }, WIN32_HR(ERROR_INSTALL_WRONG_PROCESSOR_ARCHITECTURE),
          WIN32_HR(ERROR_INSTALL_WRONG_PROCESSOR_ARCHITECTURE) },
        { "dependency", { V1, PUBLISHER, "<PackageDependency Name=\"LiberNT.Absent\" MinVersion=\"1.0.0.0\" Publisher=\"CN=LiberNT SignedPackage\"/>" },
          WIN32_HR(ERROR_INSTALL_RESOLVE_DEPENDENCY_FAILED), WIN32_HR(ERROR_INSTALL_RESOLVE_DEPENDENCY_FAILED) },
    };
    WCHAR Path[MAX_PATH];
    HRESULT hr, Detail;
    PACKAGE Package;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        winetest_push_context("%s", Cases[Index].Name);
        BuildPackage(&Package, &Cases[Index].Recipe);
        if (WritePackage(L"a.msix", &Package, Path))
        {
            hr = AddPackage(Manager, Path, &Detail);
            ok(hr == Cases[Index].Error && Detail == Cases[Index].Detail, "got %#lx, %#lx, expected %#lx, %#lx\n",
               hr, Detail, Cases[Index].Error, Cases[Index].Detail);
            CheckVersions(Manager, L"");
        }
        winetest_pop_context();
    }
}

static VOID
TestBundles(_In_ IPackageManager *Manager)
{
    static const struct
    {
        PCSTR Name;
        RECIPE Inner;
        UINT Signer;
        CHANGE Change;
        HRESULT Error;
        HRESULT Detail;
    } Cases[] =
    {
        { "bundle", { V1, PUBLISHER } },
        { "bundle, package not signed", { V1, PUBLISHER, .Change = CHANGE_NOT_SIGNED }, 0, CHANGE_NONE, TRUST_E_NOSIGNATURE, TRUST_E_NOSIGNATURE },
        { "bundle, package signed by another", { V1, PUBLISHER, .Signer = 1 }, 0, CHANGE_NONE,
          WIN32_HR(ERROR_INSTALL_FAILED), WIN32_HR(ERROR_BAD_FORMAT) },
        { "bundle, package changed", { V1, PUBLISHER, .Change = CHANGE_CONTENTS }, 0, CHANGE_NONE, APPX_E_BLOCK_HASH_INVALID, APPX_E_BLOCK_HASH_INVALID },
        { "bundle not signed", { V1, PUBLISHER }, 0, CHANGE_NOT_SIGNED, TRUST_E_NOSIGNATURE, TRUST_E_NOSIGNATURE },
        { "bundle, other architecture", { L"1.0.0.0", L"arm", PUBLISHER }, 0, CHANGE_NONE,
          WIN32_HR(ERROR_INSTALL_PACKAGE_NOT_FOUND), WIN32_HR(ERROR_INSTALL_PACKAGE_NOT_FOUND) },
    };
    WCHAR Path[MAX_PATH], Versions[256], FullName[256];
    PACKAGE Inner, Bundle;
    HRESULT hr, Detail;
    CHAR Xml[2048];
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        winetest_push_context("%s", Cases[Index].Name);
        BuildPackage(&Inner, &Cases[Index].Inner);
        StartPackage(&Bundle);
        AddEntry(&Bundle, "inner.msix", Inner.Data, Inner.Size);
        StringCchPrintfA(Xml, ARRAYSIZE(Xml), BundleManifest, PACKAGE_NAME, PUBLISHER, L"1.0.0.0", L"1.0.0.0",
                         Cases[Index].Inner.Architecture, Inner.Size);
        AddFile(&Bundle, "AppxMetadata\\AppxBundleManifest.xml", "AppxMetadata/AppxBundleManifest.xml", Xml, (DWORD)strlen(Xml), FALSE);
        FinishPackage(&Bundle, TRUE, Cases[Index].Signer, Cases[Index].Change);
        if (WritePackage(L"a.msixbundle", &Bundle, Path))
        {
            hr = AddPackage(Manager, Path, &Detail);
            ok(hr == Cases[Index].Error && Detail == Cases[Index].Detail, "got %#lx, %#lx, expected %#lx, %#lx\n",
               hr, Detail, Cases[Index].Error, Cases[Index].Detail);
            ListVersions(Manager, TRUE, Versions, FullName);
            ok(!wcscmp(Versions, Cases[Index].Error == S_OK ? L"1" : L""), "The user has the versions '%ls'\n", Versions);
        }
        winetest_pop_context();
    }
}

static BOOL
CreateSigners(VOID)
{
    static const PCWSTR Names[] = { PUBLISHER, OTHER_PUBLISHER };
    CRYPT_KEY_PROV_INFO KeyInfo = { (PWSTR)Container, (PWSTR)MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, 0, 0, NULL, AT_SIGNATURE };
    CRYPT_ALGORITHM_IDENTIFIER Algorithm = { (PSTR)szOID_RSA_SHA256RSA };
    CERT_NAME_BLOB Name;
    BYTE NameData[256];
    HCRYPTKEY Key;
    ULONG Index;

    CryptAcquireContextW(&Provider, Container, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_DELETEKEYSET);
    if (!CryptAcquireContextW(&Provider, Container, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_NEWKEYSET))
        return FALSE;
    if (!CryptGenKey(Provider, AT_SIGNATURE, 2048 << 16, &Key))
        return FALSE;
    CryptDestroyKey(Key);
    for (Index = 0; Index < ARRAYSIZE(Names); Index++)
    {
        Name.pbData = NameData;
        Name.cbData = sizeof(NameData);
        if (!CertStrToNameW(X509_ASN_ENCODING, Names[Index], CERT_X500_NAME_STR, NULL, NameData, &Name.cbData, NULL))
            return FALSE;
        Certificates[Index] = CertCreateSelfSignCertificate(Provider, &Name, 0, &KeyInfo, &Algorithm, NULL, NULL, NULL);
        if (!Certificates[Index])
            return FALSE;
    }
    return TRUE;
}

/* Adds the certificates to the roots of the machine, or takes them away */
static BOOL
TrustSigners(_In_ BOOL Trust)
{
    PCCERT_CONTEXT Found;
    HCERTSTORE Store;
    BOOL Success = TRUE;
    ULONG Index;

    Store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, CERT_SYSTEM_STORE_LOCAL_MACHINE, L"Root");
    if (!Store)
        return FALSE;
    for (Index = 0; Index < ARRAYSIZE(Certificates); Index++)
    {
        if (Trust)
        {
            Success = CertAddEncodedCertificateToStore(Store, X509_ASN_ENCODING, Certificates[Index]->pbCertEncoded,
                                                       Certificates[Index]->cbCertEncoded, CERT_STORE_ADD_ALWAYS, NULL) && Success;
        }
        else
        {
            Found = CertFindCertificateInStore(Store, X509_ASN_ENCODING, 0, CERT_FIND_EXISTING, Certificates[Index], NULL);
            Success = Found && CertDeleteCertificateFromStore(Found) && Success;
        }
    }
    CertCloseStore(Store, 0);
    return Success;
}

START_TEST(SignedPackage)
{
    static const RECIPE Good = { V1, PUBLISHER };
    WCHAR Path[MAX_PATH], Versions[256], FullName[256];
    IInspectable *Instance = NULL;
    IPackageManager *Manager = NULL;
    HRESULT hr, Detail;
    PACKAGE Package;
    char **Arguments;
    HSTRING Class;
    DWORD Length;
    ULONG Index;

    hr = RoInitialize(RO_INIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "RoInitialize returned %#lx\n", hr);
    Class = CreateHString(RuntimeClass_Windows_Management_Deployment_PackageManager);
    hr = RoActivateInstance(Class, &Instance);
    WindowsDeleteString(Class);
    if (SUCCEEDED(hr))
    {
        hr = IInspectable_QueryInterface(Instance, &IID_IPackageManager, (void **)&Manager);
        IInspectable_Release(Instance);
    }
    ok(hr == S_OK, "PackageManager is not available, hr %#lx\n", hr);
    if (FAILED(hr))
        goto Done;

    if (winetest_get_mainargs(&Arguments) > 3 && !strcmp(Arguments[2], "other"))
    {
        InstallAsOther(Manager, Arguments[3]);
        IPackageManager_Release(Manager);
        goto Done;
    }

    Length = GetTempPathW(ARRAYSIZE(TempDir), TempDir);
    StringCchPrintfW(TempDir + Length, ARRAYSIZE(TempDir) - Length, L"SignedPackage_%lu", GetCurrentProcessId());
    ok(CreateDirectoryW(TempDir, NULL), "CreateDirectoryW(%ls) failed with %lu\n", TempDir, GetLastError());
    if (CreateSigners())
    {
        ListVersions(Manager, TRUE, Versions, FullName);
        BuildPackage(&Package, &Good);
        if (WritePackage(L"a.msix", &Package, Path))
        {
            hr = AddPackage(Manager, Path, &Detail);
            ok(hr == CERT_E_UNTRUSTEDROOT && Detail == hr, "An untrusted package returned %#lx, %#lx\n", hr, Detail);
            CheckVersions(Manager, L"");
        }
        if (TrustSigners(TRUE))
        {
            TestVersions(Manager);
            TestOpenFiles(Manager);
            TestRefusals(Manager);
            TestBundles(Manager);
            ok(TrustSigners(FALSE), "The test certificates are still trusted, error %#lx\n", GetLastError());
        }
        else
        {
            skip("Only an administrator can trust the certificates of the test\n");
            TrustSigners(FALSE);
        }
    }
    else
    {
        ok(FALSE, "The certificates of the test were not made, error %#lx\n", GetLastError());
    }

    for (Index = 0; Index < ARRAYSIZE(Certificates); Index++)
    {
        if (Certificates[Index])
            CertFreeCertificateContext(Certificates[Index]);
    }
    if (Provider)
        CryptReleaseContext(Provider, 0);
    CryptAcquireContextW(&Provider, Container, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_DELETEKEYSET);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\a.msix", TempDir);
    DeleteFileW(Path);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\b.msix", TempDir);
    DeleteFileW(Path);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\a.msixbundle", TempDir);
    DeleteFileW(Path);
    ok(RemoveDirectoryW(TempDir), "RemoveDirectoryW(%ls) failed with %lu\n", TempDir, GetLastError());
    IPackageManager_Release(Manager);

Done:
    RoUninitialize();
}
