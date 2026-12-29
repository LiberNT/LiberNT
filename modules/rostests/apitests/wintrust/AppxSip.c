/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the signature of app packages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <softpub.h>
#include <mssip.h>
#include <strsafe.h>
#include <ndk/rtlfuncs.h>

#define HASH_SIZE 32
#define HASH_MAXIMUM_SIZE 64
#define TAG_SIZE 4
#define DIGEST_MAXIMUM_SIZE (TAG_SIZE + HASH_MAXIMUM_SIZE)
#define TAIL_SIZE (56 + 20 + 22)
#define PUBLISHER "CN=LiberNT AppxSip"
#define WIDEN_(Text) L##Text
#define WIDEN(Text) WIDEN_(Text)

#define MANIFEST_NAME "AppxManifest.xml"
#define BLOCK_MAP_NAME "AppxBlockMap.xml"
#define TYPES_NAME "[Content_Types].xml"
#define SIGNATURE_NAME "AppxSignature.p7x"
#define CATALOG_NAME "AppxMetadata/CodeIntegrity.cat"
#define BUNDLE_MANIFEST_NAME "AppxMetadata\\AppxBundleManifest.xml"
#define INNER_NAME "inner.msix"

typedef struct _ALGORITHM
{
    PCSTR Oid;
    ALG_ID Id;
    DWORD Size;
} ALGORITHM;

typedef struct _PACKAGE
{
    const ALGORITHM *Algorithm;
    BYTE Data[0x4000];
    DWORD Size;
    BYTE Directory[0x800];
    DWORD DirectorySize;
    DWORD Count;
    BYTE Digests[5][DIGEST_MAXIMUM_SIZE];
    DWORD DigestCount;
} PACKAGE;

static GUID PackageSubject = { 0x0AC5DF4B, 0xCE07, 0x4DE2, { 0xB7, 0x6E, 0x23, 0xC8, 0x39, 0xA0, 0x9F, 0xD1 } };
static GUID BundleSubject = { 0x0F5F58B3, 0xAADE, 0x4B9A, { 0xA4, 0x34, 0x95, 0x74, 0x2D, 0x92, 0xEC, 0xEB } };
static const ALGORITHM Sha1 = { szOID_OIWSEC_sha1, CALG_SHA1, 20 };
static const ALGORITHM Sha256 = { szOID_NIST_sha256, CALG_SHA_256, HASH_SIZE };
static const ALGORITHM Sha384 = { szOID_NIST_sha384, CALG_SHA_384, 48 };
static const ALGORITHM Sha512 = { szOID_NIST_sha512, CALG_SHA_512, HASH_MAXIMUM_SIZE };
static HCRYPTPROV Provider;
static WCHAR TempDir[MAX_PATH];

static const CHAR Manifest[] =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n"
    "<Package xmlns=\"http://schemas.microsoft.com/appx/manifest/foundation/windows10\">"
    "<Identity Name=\"LiberNT.AppxSip\" Publisher=\"" PUBLISHER "\" Version=\"1.0.0.0\" ProcessorArchitecture=\"neutral\"/>"
    "<Properties><Framework>true</Framework><DisplayName>AppxSip</DisplayName>"
    "<PublisherDisplayName>LiberNT</PublisherDisplayName><Logo>logo.png</Logo></Properties>"
    "<Resources><Resource Language=\"en-us\"/></Resources>"
    "<Dependencies><TargetDeviceFamily Name=\"Windows.Desktop\" MinVersion=\"10.0.17763.0\" MaxVersionTested=\"10.0.26100.0\"/>"
    "</Dependencies></Package>";
static const CHAR BundleManifest[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n"
    "<Bundle xmlns=\"http://schemas.microsoft.com/appx/2013/bundle\" SchemaVersion=\"4.0\">"
    "<Identity Name=\"LiberNT.AppxSip\" Publisher=\"" PUBLISHER "\" Version=\"1.0.0.0\"/>"
    "<Packages><Package Type=\"application\" Version=\"1.0.0.0\" Architecture=\"neutral\" FileName=\"" INNER_NAME "\""
    " Offset=\"%lu\" Size=\"%lu\"><Resources><Resource Language=\"en-us\"/></Resources></Package></Packages></Bundle>";
static const CHAR ContentTypes[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
    "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
    "<Default Extension=\"png\" ContentType=\"image/png\"/>"
    "<Default Extension=\"cat\" ContentType=\"application/vnd.ms-pkiseccat\"/>"
    "<Default Extension=\"xml\" ContentType=\"application/vnd.ms-appx.manifest+xml\"/>"
    "<Override PartName=\"/AppxBlockMap.xml\" ContentType=\"application/vnd.ms-appx.blockmap+xml\"/>"
    "<Override PartName=\"/AppxSignature.p7x\" ContentType=\"application/vnd.ms-appx.signature\"/></Types>";
static const CHAR BundleTypes[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
    "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
    "<Default Extension=\"msix\" ContentType=\"application/vnd.ms-appx\"/>"
    "<Default Extension=\"xml\" ContentType=\"application/vnd.ms-appx.bundlemanifest+xml\"/>"
    "<Override PartName=\"/AppxBlockMap.xml\" ContentType=\"application/vnd.ms-appx.blockmap+xml\"/>"
    "<Override PartName=\"/AppxSignature.p7x\" ContentType=\"application/vnd.ms-appx.signature\"/></Types>";

static VOID
WriteBytes(PCWSTR Path, const void *Data, DWORD Size)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Success;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%ls) failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    Success = WriteFile(File, Data, Size, &Written, NULL);
    ok(Success && Written == Size, "WriteFile(%ls) failed with %lu\n", Path, GetLastError());
    CloseHandle(File);
}

static VOID
HashTwo(const ALGORITHM *Algorithm, const void *First, DWORD FirstSize, const void *Second, DWORD SecondSize, BYTE *Hash)
{
    HCRYPTHASH Handle;
    DWORD Size = Algorithm->Size;
    BOOL Success;

    Success = CryptCreateHash(Provider, Algorithm->Id, 0, 0, &Handle);
    ok(Success, "CryptCreateHash failed with %lx\n", GetLastError());
    if (!Success)
        return;
    Success = CryptHashData(Handle, First, FirstSize, 0) && CryptHashData(Handle, Second, SecondSize, 0) &&
              CryptGetHashParam(Handle, HP_HASHVAL, Hash, &Size, 0);
    ok(Success, "Hashing failed with %lx\n", GetLastError());
    CryptDestroyHash(Handle);
}

static VOID
AddDigest(PACKAGE *Package, PCSTR Tag, const void *First, DWORD FirstSize, const void *Second, DWORD SecondSize)
{
    BYTE *Digest = Package->Digests[Package->DigestCount++];

    memcpy(Digest, Tag, TAG_SIZE);
    HashTwo(Package->Algorithm, First, FirstSize, Second, SecondSize, Digest + TAG_SIZE);
}

static VOID
Append(BYTE *Buffer, DWORD *Position, ULONGLONG Value, DWORD Size)
{
    for (; Size; Size--, Value >>= 8)
        Buffer[(*Position)++] = (BYTE)Value;
}

/* The packages of the SDK tools put the sizes after the data, except in the last two entries. */
static VOID
AddEntry(PACKAGE *Package, PCSTR Name, const void *Data, DWORD Size)
{
    const DWORD NameSize = (DWORD)strlen(Name), Offset = Package->Size;
    const DWORD Crc = RtlComputeCrc32(0, Data, Size);
    const BOOL Last = !strcmp(Name, TYPES_NAME) || !strcmp(Name, SIGNATURE_NAME);
    const DWORD Version = Last ? 20 : 45, Flags = Last ? 0 : 8;

    Append(Package->Data, &Package->Size, 0x04034B50, 4);
    Append(Package->Data, &Package->Size, Version, 2);
    Append(Package->Data, &Package->Size, Flags, 2);
    Append(Package->Data, &Package->Size, 0, 2);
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
    Append(Package->Directory, &Package->DirectorySize, Flags, 2);
    Append(Package->Directory, &Package->DirectorySize, 0, 2);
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

static VOID
GetTail(const PACKAGE *Package, BYTE *Tail)
{
    DWORD Position = 0;

    Append(Tail, &Position, 0x06064B50, 4);
    Append(Tail, &Position, 44, 8);
    Append(Tail, &Position, 45, 2);
    Append(Tail, &Position, 45, 2);
    Append(Tail, &Position, 0, 8);
    Append(Tail, &Position, Package->Count, 8);
    Append(Tail, &Position, Package->Count, 8);
    Append(Tail, &Position, Package->DirectorySize, 8);
    Append(Tail, &Position, Package->Size, 8);
    Append(Tail, &Position, 0x07064B50, 4);
    Append(Tail, &Position, 0, 4);
    Append(Tail, &Position, Package->Size + Package->DirectorySize, 8);
    Append(Tail, &Position, 1, 4);
    Append(Tail, &Position, 0x06054B50, 4);
    Append(Tail, &Position, 0, 4);
    Append(Tail, &Position, ~0ULL, 8);
    Append(Tail, &Position, ~0ULL, 4);
    Append(Tail, &Position, 0, 2);
    ok(Position == TAIL_SIZE, "The end has %lu bytes\n", Position);
}

static VOID
AddFile(PACKAGE *Package, PSTR BlockMap, size_t BlockMapSize, PCSTR Name, const void *Data, DWORD Size)
{
    BYTE Hash[HASH_SIZE];
    CHAR Text[64], File[256], Path[64];
    PSTR Slash;
    DWORD Length = ARRAYSIZE(Text);

    HashTwo(&Sha256, Data, Size, NULL, 0, Hash);
    CryptBinaryToStringA(Hash, sizeof(Hash), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, Text, &Length);
    StringCchPrintfA(File, ARRAYSIZE(File), "<File Name=\"%s\" Size=\"%lu\" LfhSize=\"%lu\"><Block Hash=\"%s\"/></File>",
                     Name, Size, (DWORD)(30 + strlen(Name)), Text);
    StringCchCatA(BlockMap, BlockMapSize, File);
    StringCchCopyA(Path, ARRAYSIZE(Path), Name);
    for (Slash = Path; *Slash; Slash++)
    {
        if (*Slash == '\\')
            *Slash = '/';
    }
    AddEntry(Package, Path, Data, Size);
}

static VOID
StartBlockMap(PSTR BlockMap, size_t BlockMapSize)
{
    StringCchCopyA(BlockMap, BlockMapSize,
                   "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\"?>\r\n"
                   "<BlockMap xmlns=\"http://schemas.microsoft.com/appx/2010/blockmap\" "
                   "HashMethod=\"http://www.w3.org/2001/04/xmlenc#sha256\">");
}

static VOID
AddLastParts(PACKAGE *Package, PSTR BlockMap, size_t BlockMapSize, PCSTR Types, BOOL Catalog)
{
    BYTE End[sizeof(Package->Directory) + TAIL_SIZE];

    StringCchCatA(BlockMap, BlockMapSize, "</BlockMap>");
    if (Catalog)
        AddEntry(Package, CATALOG_NAME, "catalog", 7);
    AddEntry(Package, BLOCK_MAP_NAME, BlockMap, (DWORD)strlen(BlockMap));
    AddEntry(Package, TYPES_NAME, Types, (DWORD)strlen(Types));

    memcpy(End, Package->Directory, Package->DirectorySize);
    GetTail(Package, End + Package->DirectorySize);
    AddDigest(Package, "AXPC", Package->Data, Package->Size, NULL, 0);
    AddDigest(Package, "AXCD", End, Package->DirectorySize + TAIL_SIZE, NULL, 0);
    AddDigest(Package, "AXCT", Types, (DWORD)strlen(Types), NULL, 0);
    AddDigest(Package, "AXBM", BlockMap, (DWORD)strlen(BlockMap), NULL, 0);
    if (Catalog)
        AddDigest(Package, "AXCI", "catalog", 7, NULL, 0);
}

static VOID
BuildPackage(PACKAGE *Package, const ALGORITHM *Algorithm, DWORD Start, BOOL Catalog)
{
    CHAR BlockMap[1024];

    ZeroMemory(Package, sizeof(*Package));
    Package->Algorithm = Algorithm;
    Package->Size = Start;
    StartBlockMap(BlockMap, ARRAYSIZE(BlockMap));
    AddFile(Package, BlockMap, ARRAYSIZE(BlockMap), "logo.png", "logo", 4);
    AddFile(Package, BlockMap, ARRAYSIZE(BlockMap), MANIFEST_NAME, Manifest, sizeof(Manifest) - 1);
    AddLastParts(Package, BlockMap, ARRAYSIZE(BlockMap), ContentTypes, Catalog);
}

/* The block map of a bundle does not list the packages */
static VOID
BuildBundle(PACKAGE *Package, const PACKAGE *Inner)
{
    CHAR BlockMap[1024], Text[1024];

    ZeroMemory(Package, sizeof(*Package));
    Package->Algorithm = &Sha256;
    StartBlockMap(BlockMap, ARRAYSIZE(BlockMap));
    AddEntry(Package, INNER_NAME, Inner->Data, Inner->Size);
    StringCchPrintfA(Text, ARRAYSIZE(Text), BundleManifest, (DWORD)(30 + strlen(INNER_NAME)), Inner->Size);
    AddFile(Package, BlockMap, ARRAYSIZE(BlockMap), BUNDLE_MANIFEST_NAME, Text, (DWORD)strlen(Text));
    AddLastParts(Package, BlockMap, ARRAYSIZE(BlockMap), BundleTypes, FALSE);
}

static VOID
FinishPackage(PACKAGE *Package)
{
    BYTE Tail[TAIL_SIZE];

    GetTail(Package, Tail);
    memcpy(Package->Data + Package->Size, Package->Directory, Package->DirectorySize);
    Package->Size += Package->DirectorySize;
    memcpy(Package->Data + Package->Size, Tail, sizeof(Tail));
    Package->Size += sizeof(Tail);
}

static VOID
RemoveZip64(PACKAGE *Package)
{
    BYTE *End = Package->Data + Package->Size - TAIL_SIZE;
    DWORD Position = 0;

    Append(End, &Position, 0x06054B50, 4);
    Append(End, &Position, 0, 4);
    Append(End, &Position, Package->Count, 2);
    Append(End, &Position, Package->Count, 2);
    Append(End, &Position, Package->DirectorySize, 4);
    Append(End, &Position, Package->Size - TAIL_SIZE - Package->DirectorySize, 4);
    Append(End, &Position, 0, 2);
    Package->Size -= TAIL_SIZE - Position;
}

/* One deflate block that is not compressed */
static VOID
AddDeflatedSignature(PACKAGE *Package, const BYTE *Signature, DWORD Size)
{
    BYTE Packed[4096 + 5] = { 1, LOBYTE(Size), HIBYTE(Size), (BYTE)~LOBYTE(Size), (BYTE)~HIBYTE(Size) };
    const DWORD Crc = RtlComputeCrc32(0, Signature, Size), Header = Package->Size, Record = Package->DirectorySize;

    memcpy(Packed + 5, Signature, Size);
    AddEntry(Package, SIGNATURE_NAME, Packed, Size + 5);
    Package->Data[Header + 8] = 8;
    memcpy(Package->Data + Header + 14, &Crc, 4);
    memcpy(Package->Data + Header + 22, &Size, 4);
    Package->Directory[Record + 10] = 8;
    memcpy(Package->Directory + Record + 16, &Crc, 4);
    memcpy(Package->Directory + Record + 24, &Size, 4);
}

/* The record of the signature, the last one, as in a package over 4 GB */
static VOID
UseZip64Record(PACKAGE *Package, DWORD Offset, DWORD Size, BOOL Sizes)
{
    BYTE *Record = Package->Directory + Package->DirectorySize - strlen(SIGNATURE_NAME) - 46;

    Record[30] = Sizes ? 28 : 12;
    memset(Record + 42, 0xFF, 4);
    Append(Package->Directory, &Package->DirectorySize, 1, 2);
    Append(Package->Directory, &Package->DirectorySize, Record[30] - 4, 2);
    if (Sizes)
    {
        memset(Record + 20, 0xFF, 8);
        Append(Package->Directory, &Package->DirectorySize, Size, 8);
        Append(Package->Directory, &Package->DirectorySize, Size, 8);
    }
    Append(Package->Directory, &Package->DirectorySize, Offset, 8);
}

static VOID
InitSubject(SIP_SUBJECTINFO *Subject, GUID *Type, PCWSTR Path)
{
    ZeroMemory(Subject, sizeof(*Subject));
    Subject->cbSize = sizeof(*Subject);
    Subject->pgSubjectType = Type;
    Subject->hFile = INVALID_HANDLE_VALUE;
    Subject->pwsFileName = Path;
    Subject->pwsDisplayName = Path;
    Subject->hProv = Provider;
    Subject->DigestAlgorithm.pszObjId = (PSTR)szOID_NIST_sha256;
    Subject->dwEncodingType = X509_ASN_ENCODING | PKCS_7_ASN_ENCODING;
}

static VOID
InitDigest(SIP_INDIRECT_DATA *Data, const GUID *Type, BYTE *Digest, DWORD Size)
{
    static BYTE SipInfo[] =
    {
        0x30, 0x27, 0x02, 0x04, 0x01, 0x01, 0x00, 0x00, 0x04, 0x10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x02, 0x01, 0x00, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00
    };

    memcpy(SipInfo + 10, Type, sizeof(*Type));
    ZeroMemory(Data, sizeof(*Data));
    Data->Data.pszObjId = (PSTR)SPC_SIPINFO_OBJID;
    Data->Data.Value.cbData = sizeof(SipInfo);
    Data->Data.Value.pbData = SipInfo;
    Data->DigestAlgorithm.pszObjId = (PSTR)szOID_NIST_sha256;
    Data->Digest.cbData = Size;
    Data->Digest.pbData = Digest;
}

static VOID
SetImageData(SIP_INDIRECT_DATA *Data)
{
    static BYTE ImageData[] = { 0x30, 0x09, 0x03, 0x01, 0x00, 0xA0, 0x04, 0xA2, 0x02, 0x80, 0x00 };

    Data->Data.pszObjId = (PSTR)SPC_PE_IMAGE_DATA_OBJID;
    Data->Data.Value.cbData = sizeof(ImageData);
    Data->Data.Value.pbData = ImageData;
}

static LONG
VerifyTrust(PCWSTR Path, GUID *Type, HANDLE Handle)
{
    GUID Action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_FILE_INFO File = { sizeof(File), Path, Handle, Type };
    WINTRUST_DATA Data = { sizeof(Data) };
    LONG Status;

    Data.dwUIChoice = WTD_UI_NONE;
    Data.dwStateAction = WTD_STATEACTION_VERIFY;
    Data.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;
    Data.dwUnionChoice = WTD_CHOICE_FILE;
    Data.pFile = &File;
    Status = WinVerifyTrust(INVALID_HANDLE_VALUE, &Action, &Data);
    Data.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(INVALID_HANDLE_VALUE, &Action, &Data);
    return Status;
}

static BOOL
SignData(HCRYPTPROV KeyProvider, PCCERT_CONTEXT Cert, const SIP_INDIRECT_DATA *Data, CRYPT_ATTR_BLOB *Nested, BYTE *Message,
         DWORD *Size)
{
    static const BYTE OpusInfo[] = { 0x30, 0x00 };
    CMSG_SIGNER_ENCODE_INFO Signer = { sizeof(Signer) };
    CMSG_SIGNED_ENCODE_INFO SignedInfo = { sizeof(SignedInfo) };
    CRYPT_ATTR_BLOB OpusBlob = { sizeof(OpusInfo), (BYTE *)OpusInfo };
    CRYPT_ATTRIBUTE Attribute = { (PSTR)SPC_SP_OPUS_INFO_OBJID, 1, &OpusBlob };
    CRYPT_ATTRIBUTE NestedAttribute = { (PSTR)szOID_NESTED_SIGNATURE, 1, Nested };
    CERT_BLOB CertBlob = { Cert->cbCertEncoded, Cert->pbCertEncoded };
    BYTE Content[1024];
    DWORD ContentSize = sizeof(Content);
    HCRYPTMSG Msg;
    BOOL Success;

    if (!CryptEncodeObject(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, SPC_INDIRECT_DATA_OBJID, Data, Content, &ContentSize))
        return FALSE;
    Signer.pCertInfo = Cert->pCertInfo;
    Signer.hCryptProv = KeyProvider;
    Signer.dwKeySpec = AT_SIGNATURE;
    Signer.HashAlgorithm.pszObjId = (PSTR)szOID_NIST_sha256;
    Signer.cAuthAttr = 1;
    Signer.rgAuthAttr = &Attribute;
    Signer.cUnauthAttr = Nested ? 1 : 0;
    Signer.rgUnauthAttr = &NestedAttribute;
    SignedInfo.cSigners = 1;
    SignedInfo.rgSigners = &Signer;
    SignedInfo.cCertEncoded = 1;
    SignedInfo.rgCertEncoded = &CertBlob;
    Msg = CryptMsgOpenToEncode(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, 0, CMSG_SIGNED, &SignedInfo,
                               (PSTR)SPC_INDIRECT_DATA_OBJID, NULL);
    if (!Msg)
        return FALSE;
    Success = CryptMsgUpdate(Msg, Content, ContentSize, TRUE) && CryptMsgGetParam(Msg, CMSG_CONTENT_PARAM, 0, Message, Size);
    CryptMsgClose(Msg);
    return Success;
}

/* A signed message that holds a list of certificates. Its fields are not those of a digest. */
static BOOL
SignList(HCRYPTPROV KeyProvider, PCCERT_CONTEXT Cert, BYTE *Message, DWORD *Size)
{
    static BYTE Identifier[300];
    CMSG_SIGNER_ENCODE_INFO Signer = { sizeof(Signer) };
    CMSG_SIGNED_ENCODE_INFO SignedInfo = { sizeof(SignedInfo) };
    CTL_INFO List = { CTL_V1 };
    BYTE Content[1024];
    DWORD ContentSize = sizeof(Content);
    HCRYPTMSG Msg;
    BOOL Success;

    memset(Identifier, 1, sizeof(Identifier));
    List.ListIdentifier.cbData = sizeof(Identifier);
    List.ListIdentifier.pbData = Identifier;
    List.SubjectAlgorithm.pszObjId = (PSTR)szOID_NIST_sha256;
    if (!CryptEncodeObject(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, PKCS_CTL, &List, Content, &ContentSize))
        return FALSE;
    Signer.pCertInfo = Cert->pCertInfo;
    Signer.hCryptProv = KeyProvider;
    Signer.dwKeySpec = AT_SIGNATURE;
    Signer.HashAlgorithm.pszObjId = (PSTR)szOID_NIST_sha256;
    SignedInfo.cSigners = 1;
    SignedInfo.rgSigners = &Signer;
    Msg = CryptMsgOpenToEncode(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, 0, CMSG_SIGNED, &SignedInfo, (PSTR)szOID_CTL, NULL);
    if (!Msg)
        return FALSE;
    Success = CryptMsgUpdate(Msg, Content, ContentSize, TRUE) && CryptMsgGetParam(Msg, CMSG_CONTENT_PARAM, 0, Message, Size);
    CryptMsgClose(Msg);
    return Success;
}

static BOOL
HasNestedMessage(const BYTE *Message, DWORD MessageSize)
{
    HCRYPTMSG Msg = CryptMsgOpenToDecode(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, 0, 0, 0, NULL, NULL);
    DWORD Size = 0;
    BOOL Success;

    Success = CryptMsgUpdate(Msg, Message, MessageSize, TRUE) &&
              CryptMsgGetParam(Msg, CMSG_SIGNER_UNAUTH_ATTR_PARAM, 0, NULL, &Size) && Size;
    CryptMsgClose(Msg);
    return Success;
}

typedef enum _CHANGE
{
    ChangeNothing, ChangeContents, ChangeDirectory, ChangeMadeBy, ChangeMagic, ChangeTrailing, ChangeComment, ChangeGap,
    ChangeCut, ChangePrefix, ChangeNoSignature, ChangeShortSignature, ChangeNoZip64, ChangeDeflated, ChangeLocalName, ChangeTwice,
    ChangeStart, ChangeImageData, ChangeLocalExtra, ChangeRecordExtra, ChangeRecordComment, ChangeAlgorithm,
    ChangeLargeOffset, ChangeLargeAll, ChangeTime, ChangeLocalTime, ChangeVersion, ChangeAttributes, ChangeFlags, ChangeCrc,
    ChangeMasked, ChangeRecordFirst, ChangeNestedList
} CHANGE;

/* The digest is written as the tags that it has to hold: P, D, T, B and C, in lower case with a wrong value */
static const struct
{
    PCSTR Name;
    PCWSTR File;
    PCSTR Digest;
    BOOL Catalog;
    CHANGE Change;
    LONG Status;
    BOOL Bundle;
    const ALGORITHM *Algorithm;
} Cases[] =
{
    { "good", L"a.msix", "PDTB", FALSE, ChangeNothing, CERT_E_UNTRUSTEDROOT },
    { "appx", L"a.appx", "PDTB", FALSE, ChangeNothing, CERT_E_UNTRUSTEDROOT },
    { "zip", L"a.zip", "PDTB", FALSE, ChangeNothing, TRUST_E_SUBJECT_FORM_UNKNOWN },
    { "bundle name", L"a.msixbundle", "PDTB", FALSE, ChangeNothing, TRUST_E_SUBJECT_FORM_UNKNOWN },
    { "wrong contents digest", L"a.msix", "pDTB", FALSE, ChangeNothing, TRUST_E_BAD_DIGEST },
    { "wrong directory digest", L"a.msix", "PdTB", FALSE, ChangeNothing, TRUST_E_BAD_DIGEST },
    { "wrong types digest", L"a.msix", "PDtB", FALSE, ChangeNothing, CERT_E_UNTRUSTEDROOT },
    { "wrong block map digest", L"a.msix", "PDTb", FALSE, ChangeNothing, CERT_E_UNTRUSTEDROOT },
    { "no contents digest", L"a.msix", "DTB", FALSE, ChangeNothing, TRUST_E_BAD_DIGEST },
    { "no directory digest", L"a.msix", "PTB", FALSE, ChangeNothing, TRUST_E_BAD_DIGEST },
    { "no types digest", L"a.msix", "PDB", FALSE, ChangeNothing, TRUST_E_BAD_DIGEST },
    { "no block map digest", L"a.msix", "PDT", FALSE, ChangeNothing, TRUST_E_BAD_DIGEST },
    { "other order", L"a.msix", "BTDP", FALSE, ChangeNothing, TRUST_E_BAD_DIGEST },
    { "digest twice", L"a.msix", "PDTBP", FALSE, ChangeNothing, TRUST_E_BAD_DIGEST },
    { "unknown digest", L"a.msix", "PDTBX", FALSE, ChangeNothing, TRUST_E_BAD_DIGEST },
    { "no digest", L"a.msix", "", FALSE, ChangeNothing, TRUST_E_BAD_DIGEST },
    { "catalog", L"a.msix", "PDTBC", TRUE, ChangeNothing, CERT_E_UNTRUSTEDROOT },
    { "wrong catalog digest", L"a.msix", "PDTBc", TRUE, ChangeNothing, CERT_E_UNTRUSTEDROOT },
    { "no catalog digest", L"a.msix", "PDTB", TRUE, ChangeNothing, CERT_E_UNTRUSTEDROOT },
    { "changed contents", L"a.msix", "PDTB", FALSE, ChangeContents, TRUST_E_BAD_DIGEST },
    { "changed directory", L"a.msix", "PDTB", FALSE, ChangeDirectory, TRUST_E_BAD_DIGEST },
    { "made by ZIP 2.0", L"a.msix", "PDTB", FALSE, ChangeMadeBy, TRUST_E_BAD_DIGEST },
    { "trailing bytes", L"a.msix", "PDTB", FALSE, ChangeTrailing, TRUST_E_BAD_DIGEST },
    { "comment", L"a.msix", "PDTB", FALSE, ChangeComment, TRUST_E_BAD_DIGEST },
    { "gap", L"a.msix", "PDTB", FALSE, ChangeGap, TRUST_E_BAD_DIGEST },
    { "wrong magic", L"a.msix", "PDTB", FALSE, ChangeMagic, TRUST_E_SUBJECT_FORM_UNKNOWN },
    { "short signature", L"a.msix", "PDTB", FALSE, ChangeShortSignature, TRUST_E_SUBJECT_FORM_UNKNOWN },
    { "no ZIP64", L"a.msix", "PDTB", FALSE, ChangeNoZip64, TRUST_E_BAD_DIGEST },
    { "deflated signature", L"a.msix", "PDTB", FALSE, ChangeDeflated, CERT_E_UNTRUSTEDROOT },
    { "other local name", L"a.msix", "PDTB", FALSE, ChangeLocalName, TRUST_E_SUBJECT_FORM_UNKNOWN },
    { "extra field in the local header", L"a.msix", "PDTB", FALSE, ChangeLocalExtra, TRUST_E_BAD_DIGEST },
    { "extra field in the directory", L"a.msix", "PDTB", FALSE, ChangeRecordExtra, TRUST_E_BAD_DIGEST },
    { "comment in the directory", L"a.msix", "PDTB", FALSE, ChangeRecordComment, TRUST_E_BAD_DIGEST },
    { "bytes before the first entry", L"a.msix", "PDTB", FALSE, ChangeStart, TRUST_E_BAD_DIGEST },
    { "signature of a program", L"a.msix", "PDTB", FALSE, ChangeImageData, CERT_E_UNTRUSTEDROOT },
    { "signature twice", L"a.msix", "PDTB", FALSE, ChangeTwice, TRUST_E_SUBJECT_FORM_UNKNOWN },
    { "cut", L"a.msix", "PDTB", FALSE, ChangeCut, TRUST_E_SUBJECT_FORM_UNKNOWN },
    { "prefix", L"a.msix", "PDTB", FALSE, ChangePrefix, TRUST_E_SUBJECT_FORM_UNKNOWN },
    { "no signature", L"a.msix", "PDTB", FALSE, ChangeNoSignature, TRUST_E_NOSIGNATURE },
    { "bundle", L"a.msixbundle", "PDTB", FALSE, ChangeNothing, CERT_E_UNTRUSTEDROOT, TRUE },
    { "appxbundle", L"a.appxbundle", "PDTB", FALSE, ChangeNothing, CERT_E_UNTRUSTEDROOT, TRUE },
    { "bundle with a package name", L"a.msix", "PDTB", FALSE, ChangeNothing, TRUST_E_SUBJECT_FORM_UNKNOWN, TRUE },
    { "bundle, wrong contents digest", L"a.msixbundle", "pDTB", FALSE, ChangeNothing, TRUST_E_BAD_DIGEST, TRUE },
    { "bundle, changed contents", L"a.msixbundle", "PDTB", FALSE, ChangeContents, TRUST_E_BAD_DIGEST, TRUE },
    { "bundle, changed directory", L"a.msixbundle", "PDTB", FALSE, ChangeDirectory, TRUST_E_BAD_DIGEST, TRUE },
    { "bundle, no signature", L"a.msixbundle", "PDTB", FALSE, ChangeNoSignature, TRUST_E_NOSIGNATURE, TRUE },
    { "needless ZIP64 offset", L"a.msix", "PDTB", FALSE, ChangeLargeOffset, TRUST_E_BAD_DIGEST },
    { "needless ZIP64 offset and sizes", L"a.msix", "PDTB", FALSE, ChangeLargeAll, TRUST_E_BAD_DIGEST },
    { "other time", L"a.msix", "PDTB", FALSE, ChangeTime, CERT_E_UNTRUSTEDROOT },
    { "other local time", L"a.msix", "PDTB", FALSE, ChangeLocalTime, TRUST_E_BAD_DIGEST },
    { "signature needs ZIP 4.5", L"a.msix", "PDTB", FALSE, ChangeVersion, TRUST_E_BAD_DIGEST },
    { "attributes", L"a.msix", "PDTB", FALSE, ChangeAttributes, TRUST_E_BAD_DIGEST },
    { "other local flags", L"a.msix", "PDTB", FALSE, ChangeFlags, TRUST_E_BAD_DIGEST },
    { "wrong CRC", L"a.msix", "PDTB", FALSE, ChangeCrc, TRUST_E_SUBJECT_FORM_UNKNOWN },
    { "masked headers", L"a.msix", "PDTB", FALSE, ChangeMasked, TRUST_E_SUBJECT_FORM_UNKNOWN },
    { "record of the signature first", L"a.msix", "PDTB", FALSE, ChangeRecordFirst, TRUST_E_BAD_DIGEST },
    { "nested list", L"a.msix", "PDTB", FALSE, ChangeNestedList, CERT_E_UNTRUSTEDROOT },
    { "SHA-1", L"a.msix", "PDTB", FALSE, ChangeNothing, TRUST_E_BAD_DIGEST, FALSE, &Sha1 },
    { "SHA-384", L"a.msix", "PDTB", FALSE, ChangeNothing, CERT_E_UNTRUSTEDROOT, FALSE, &Sha384 },
    { "SHA-384, wrong contents digest", L"a.msix", "pDTB", FALSE, ChangeNothing, TRUST_E_BAD_DIGEST, FALSE, &Sha384 },
    { "SHA-512", L"a.msix", "PDTB", FALSE, ChangeNothing, CERT_E_UNTRUSTEDROOT, FALSE, &Sha512 },
    { "SHA-512, wrong directory digest", L"a.msix", "PdTB", FALSE, ChangeNothing, TRUST_E_BAD_DIGEST, FALSE, &Sha512 },
    { "SHA-256 named SHA-384", L"a.msix", "PDTB", FALSE, ChangeAlgorithm, TRUST_E_BAD_DIGEST },
};

static DWORD
MakeDigest(const PACKAGE *Package, PCSTR Layout, BYTE *Digest)
{
    static const CHAR Letters[] = "PDTBC";
    const DWORD DigestSize = TAG_SIZE + Package->Algorithm->Size;
    DWORD Size = TAG_SIZE;
    PCSTR Letter;

    memcpy(Digest, "APPX", TAG_SIZE);
    for (; *Layout; Layout++, Size += DigestSize)
    {
        Letter = strchr(Letters, toupper(*Layout));
        if (Letter)
            memcpy(Digest + Size, Package->Digests[Letter - Letters], DigestSize);
        else
            memcpy(Digest + Size, "AXZZ", TAG_SIZE);
        if (islower(*Layout))
            Digest[Size + TAG_SIZE] ^= 1;
    }
    return Size;
}

/* No digest covers the local header and the record of the signature */
static VOID
ChangeSignatureEntry(BYTE *Header, BYTE *Record, CHANGE Change)
{
    if (Change == ChangeTime || Change == ChangeLocalTime)
        Header[10] ^= 1;
    if (Change == ChangeTime)
        Record[12] ^= 1;
    if (Change == ChangeVersion)
        Header[4] = Record[6] = 45;
    if (Change == ChangeAttributes)
        Record[38] = FILE_ATTRIBUTE_ARCHIVE;
    if (Change == ChangeFlags)
        Header[7] = 8;
    if (Change == ChangeCrc)
        Record[16] = Header[14] ^= 1;
    if (Change == ChangeMasked)
        Record[9] = Header[7] = 0x20;
}

static VOID
CheckGet(const SIP_DISPATCH_INFO *Sip, GUID *Type, PCWSTR Path, const BYTE *Message, DWORD MessageSize)
{
    SIP_SUBJECTINFO Subject;
    BYTE Buffer[4096];
    DWORD Encoding = 0, Size = 0;
    BOOL Success;

    InitSubject(&Subject, Type, Path);
    Success = Sip->pfGet(&Subject, &Encoding, 0, &Size, NULL);
    ok(Success && Size == MessageSize, "The size query gave %d, error %lx, size %lu, expected %lu\n", Success, GetLastError(),
       Size, MessageSize);
    ok(Encoding == (X509_ASN_ENCODING | PKCS_7_ASN_ENCODING), "Encoding is %lx\n", Encoding);
    Size = MessageSize - 1;
    SetLastError(0xdeadbeef);
    Success = Sip->pfGet(&Subject, &Encoding, 0, &Size, Buffer);
    ok(!Success && GetLastError() == ERROR_INSUFFICIENT_BUFFER && Size == MessageSize,
       "A small buffer gave %d, error %lx, size %lu\n", Success, GetLastError(), Size);
    Size = sizeof(Buffer);
    Success = Sip->pfGet(&Subject, &Encoding, 0, &Size, Buffer);
    ok(Success && Size == MessageSize && !memcmp(Buffer, Message, MessageSize), "Reading gave %d, error %lx, size %lu\n",
       Success, GetLastError(), Size);
    Size = sizeof(Buffer);
    SetLastError(0xdeadbeef);
    Success = Sip->pfGet(&Subject, &Encoding, 1, &Size, Buffer);
    ok(!Success && GetLastError() == (DWORD)CRYPT_E_NO_MATCH, "Message 1 gave %d, error %lx\n", Success, GetLastError());
}

static VOID
TestCase(DWORD Case, const SIP_DISPATCH_INFO *Sip, HCRYPTPROV KeyProvider, PCCERT_CONTEXT Cert)
{
    static PACKAGE Package, Inner;
    GUID *Type = Cases[Case].Bundle ? &BundleSubject : &PackageSubject;
    static const BYTE ExtraField[] = { 0xFE, 0xCA, 2, 0, 1, 2 };
    const CHANGE Change = Cases[Case].Change;
    BYTE Signature[4096], Digest[TAG_SIZE + 5 * DIGEST_MAXIMUM_SIZE], Record[128];
    DWORD SignatureSize = sizeof(Signature) - TAG_SIZE, DigestSize, Size, Encoding, SignatureOffset, SignatureEnd, Extra;
    SIP_SUBJECTINFO Subject;
    BYTE List[2048];
    CRYPT_ATTR_BLOB Nested = { sizeof(List), List };
    WCHAR Path[MAX_PATH];
    HANDLE File;
    SIP_INDIRECT_DATA Data;
    GUID Guid = { 0 };
    LONG Status;
    BOOL Success;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", TempDir, Cases[Case].File);
    if (Cases[Case].Bundle)
    {
        BuildPackage(&Inner, &Sha256, 0, FALSE);
        FinishPackage(&Inner);
        BuildBundle(&Package, &Inner);
    }
    else
    {
        BuildPackage(&Package, Cases[Case].Algorithm ? Cases[Case].Algorithm : &Sha256, Change == ChangeStart ? 4 : 0,
                     Cases[Case].Catalog);
    }
    DigestSize = MakeDigest(&Package, Cases[Case].Digest, Digest);
    InitDigest(&Data, Type, Digest, DigestSize);
    Data.DigestAlgorithm.pszObjId = (PSTR)(Change == ChangeAlgorithm ? &Sha384 : Package.Algorithm)->Oid;
    if (Change == ChangeImageData)
        SetImageData(&Data);
    if (Change == ChangeNestedList)
    {
        Success = SignList(KeyProvider, Cert, List, &Nested.cbData);
        ok(Success, "Signing the list failed with %lx\n", GetLastError());
        if (!Success)
            return;
    }
    Success = SignData(KeyProvider, Cert, &Data, Change == ChangeNestedList ? &Nested : NULL, Signature + TAG_SIZE, &SignatureSize);
    ok(Success, "Signing failed with %lx\n", GetLastError());
    if (!Success)
        return;
    if (Change == ChangeNestedList)
        ok(HasNestedMessage(Signature + TAG_SIZE, SignatureSize), "The signature has no nested message\n");
    memcpy(Signature, Change == ChangeMagic ? "PKCY" : "PKCX", TAG_SIZE);
    Size = Change == ChangeShortSignature ? 200 : TAG_SIZE + SignatureSize;
    SignatureOffset = Package.Size;
    if (Change == ChangeDeflated)
        AddDeflatedSignature(&Package, Signature, Size);
    else if (Change != ChangeNoSignature)
        AddEntry(&Package, SIGNATURE_NAME, Signature, Size);
    if (Change == ChangeTwice)
        AddEntry(&Package, SIGNATURE_NAME, Signature, Size);
    if (Change == ChangeLocalName)
        Package.Data[SignatureOffset + 30] = 'B';
    if (Change == ChangeLocalExtra)
    {
        Extra = SignatureOffset + 30 + (DWORD)strlen(SIGNATURE_NAME);
        memmove(Package.Data + Extra + sizeof(ExtraField), Package.Data + Extra, Package.Size - Extra);
        memcpy(Package.Data + Extra, ExtraField, sizeof(ExtraField));
        Package.Data[SignatureOffset + 28] = sizeof(ExtraField);
        Package.Size += sizeof(ExtraField);
    }
    if (Change == ChangeRecordExtra || Change == ChangeRecordComment)
    {
        Package.Directory[Package.DirectorySize - strlen(SIGNATURE_NAME) - (Change == ChangeRecordExtra ? 16 : 14)] =
            sizeof(ExtraField);
        memcpy(Package.Directory + Package.DirectorySize, ExtraField, sizeof(ExtraField));
        Package.DirectorySize += sizeof(ExtraField);
    }
    ChangeSignatureEntry(Package.Data + SignatureOffset, Package.Directory + Package.DirectorySize - strlen(SIGNATURE_NAME) - 46, Change);
    if (Change == ChangeLargeOffset || Change == ChangeLargeAll)
        UseZip64Record(&Package, SignatureOffset, Size, Change == ChangeLargeAll);
    if (Change == ChangeRecordFirst)
    {
        Extra = 46 + (DWORD)strlen(SIGNATURE_NAME);
        memcpy(Record, Package.Directory + Package.DirectorySize - Extra, Extra);
        memmove(Package.Directory + Extra, Package.Directory, Package.DirectorySize - Extra);
        memcpy(Package.Directory, Record, Extra);
    }
    SignatureEnd = Package.Size;
    if (Change == ChangeContents)
        Package.Data[30 + strlen(Cases[Case].Bundle ? INNER_NAME : "logo.png")] ^= 1;
    if (Change == ChangeDirectory)
        Package.Directory[38] ^= 0x20;
    if (Change == ChangeMadeBy)
        Package.Directory[4] = 20;
    if (Change == ChangeGap)
        Package.Size += 4;
    FinishPackage(&Package);
    if (Change == ChangeNoZip64)
        RemoveZip64(&Package);
    if (Change == ChangeTrailing || Change == ChangeComment)
        Package.Size += 4;
    if (Change == ChangeComment)
        Package.Data[Package.Size - 6] = 4;
    if (Change == ChangeCut)
        Package.Size -= 30;
    if (Change == ChangePrefix)
    {
        memmove(Package.Data + 4, Package.Data, Package.Size);
        Package.Size += 4;
    }
    ok(SignatureEnd < Package.Size && Package.Size <= sizeof(Package.Data), "The package has %lu bytes\n", Package.Size);
    WriteBytes(Path, Package.Data, Package.Size);

    Status = VerifyTrust(Path, NULL, NULL);
    ok(Status == Cases[Case].Status, "Status is %lx, expected %lx\n", Status, Cases[Case].Status);
    if (Cases[Case].Status != TRUST_E_SUBJECT_FORM_UNKNOWN)
    {
        File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%ls) failed with %lu\n", Path, GetLastError());
        Status = VerifyTrust(Path, Type, File);
        ok(Status == Cases[Case].Status, "Status with a handle is %lx, expected %lx\n", Status, Cases[Case].Status);
        ok(CloseHandle(File), "CloseHandle failed with %lu\n", GetLastError());
    }

    SetLastError(0xdeadbeef);
    Success = CryptSIPRetrieveSubjectGuid(Path, NULL, &Guid);
    if (Cases[Case].Status == TRUST_E_SUBJECT_FORM_UNKNOWN)
        ok(!Success && GetLastError() == TRUST_E_SUBJECT_FORM_UNKNOWN, "The subject gave %d, error %lx\n", Success, GetLastError());
    else
        ok(Success && IsEqualGUID(&Guid, Type), "The subject gave %d, error %lx\n", Success, GetLastError());

    if (Change == ChangeNothing && Cases[Case].Status != TRUST_E_SUBJECT_FORM_UNKNOWN)
        CheckGet(Sip, Type, Path, Signature + TAG_SIZE, SignatureSize);
    if (Change == ChangeNoSignature)
    {
        InitSubject(&Subject, Type, Path);
        Size = 0;
        SetLastError(0xdeadbeef);
        Success = Sip->pfGet(&Subject, &Encoding, 0, &Size, NULL);
        ok(!Success && GetLastError() == ERROR_INVALID_PARAMETER, "No signature gave %d, error %lx\n", Success, GetLastError());
    }
    if (Cases[Case].Status == TRUST_E_SUBJECT_FORM_UNKNOWN && !Cases[Case].Bundle && wcscmp(Cases[Case].File, L"a.msix"))
    {
        InitSubject(&Subject, Type, Path);
        Size = 0;
        SetLastError(0xdeadbeef);
        Success = Sip->pfGet(&Subject, &Encoding, 0, &Size, NULL);
        ok(!Success && GetLastError() == ERROR_NOT_SUPPORTED, "Another name gave %d, error %lx\n", Success, GetLastError());
    }
    ok(DeleteFileW(Path), "DeleteFileW(%ls) failed with %lu\n", Path, GetLastError());
}

/* A program whose certificate table holds a package: the digest in the signature is the one of the program */
static VOID
TestProgram(HCRYPTPROV KeyProvider, PCCERT_CONTEXT Cert)
{
    static GUID ImageSubject = { 0xC689AAB8, 0x8E78, 0x11D0, { 0x8C, 0x47, 0x00, 0xC0, 0x4F, 0xC2, 0x95, 0xEE } };
    static PACKAGE Package;
    const DWORD HeaderSize = sizeof(IMAGE_DOS_HEADER) + sizeof(IMAGE_NT_HEADERS64);
    BYTE Header[sizeof(IMAGE_DOS_HEADER) + sizeof(IMAGE_NT_HEADERS64)] = { 0 }, Signature[4096], Digest[HASH_SIZE];
    BYTE Hashed[sizeof(Header)];
    IMAGE_DOS_HEADER *Dos = (IMAGE_DOS_HEADER *)Header;
    IMAGE_NT_HEADERS64 *Nt = (IMAGE_NT_HEADERS64 *)(Header + sizeof(*Dos));
    IMAGE_DATA_DIRECTORY *Security = &Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_SECURITY];
    const DWORD CheckSum = (DWORD)((BYTE *)&Nt->OptionalHeader.CheckSum - Header), Entry = (DWORD)((BYTE *)Security - Header);
    DWORD SignatureSize = sizeof(Signature) - TAG_SIZE, Size;
    SIP_INDIRECT_DATA Data;
    WCHAR Path[MAX_PATH];
    LONG Status;
    BOOL Success;

    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = sizeof(*Dos);
    Nt->Signature = IMAGE_NT_SIGNATURE;
    Nt->FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64;
    Nt->FileHeader.SizeOfOptionalHeader = sizeof(Nt->OptionalHeader);
    Nt->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE;
    Nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    Nt->OptionalHeader.SectionAlignment = 0x1000;
    Nt->OptionalHeader.FileAlignment = 0x200;
    Nt->OptionalHeader.SizeOfImage = 0x1000;
    Nt->OptionalHeader.SizeOfHeaders = HeaderSize;
    Nt->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    memcpy(Hashed, Header, CheckSum);
    Size = CheckSum;
    memcpy(Hashed + Size, Header + CheckSum + sizeof(DWORD), Entry - CheckSum - sizeof(DWORD));
    Size += Entry - CheckSum - sizeof(DWORD);
    memcpy(Hashed + Size, Header + Entry + sizeof(*Security), HeaderSize - Entry - sizeof(*Security));
    Size += HeaderSize - Entry - sizeof(*Security);
    HashTwo(&Sha256, Hashed, Size, NULL, 0, Digest);

    InitDigest(&Data, &ImageSubject, Digest, sizeof(Digest));
    SetImageData(&Data);
    Success = SignData(KeyProvider, Cert, &Data, NULL, Signature + TAG_SIZE, &SignatureSize);
    ok(Success, "Signing failed with %lx\n", GetLastError());
    if (!Success)
        return;
    memcpy(Signature, "PKCX", TAG_SIZE);

    BuildPackage(&Package, &Sha256, HeaderSize, FALSE);
    AddEntry(&Package, SIGNATURE_NAME, Signature, TAG_SIZE + SignatureSize);
    FinishPackage(&Package);
    Security->VirtualAddress = HeaderSize;
    Security->Size = Package.Size - HeaderSize;
    memcpy(Package.Data, Header, HeaderSize);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\a.msix", TempDir);
    WriteBytes(Path, Package.Data, Package.Size);

    Status = VerifyTrust(Path, &PackageSubject, NULL);
    ok(Status == TRUST_E_BAD_DIGEST, "Status is %lx\n", Status);
    ok(DeleteFileW(Path), "DeleteFileW(%ls) failed with %lu\n", Path, GetLastError());
}

START_TEST(AppxSip)
{
    static const WCHAR Container[] = L"LiberNT AppxSip test";
    CRYPT_KEY_PROV_INFO KeyInfo = { (PWSTR)Container, (PWSTR)MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, 0, 0, NULL, AT_SIGNATURE };
    CRYPT_ALGORITHM_IDENTIFIER Algorithm = { (PSTR)szOID_RSA_SHA256RSA };
    BYTE NameData[128];
    CERT_NAME_BLOB Name = { sizeof(NameData), NameData };
    PCCERT_CONTEXT Cert = NULL;
    HCRYPTPROV KeyProvider = 0;
    HCRYPTKEY Key = 0;
    SIP_DISPATCH_INFO Sip[2] = { { sizeof(Sip[0]) }, { sizeof(Sip[0]) } };
    DWORD Length, Case;
    BOOL Success;

    Success = CryptAcquireContextW(&Provider, NULL, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_VERIFYCONTEXT);
    ok(Success, "CryptAcquireContextW failed with %lx\n", GetLastError());
    Length = GetTempPathW(ARRAYSIZE(TempDir), TempDir);
    ok(Length && Length < ARRAYSIZE(TempDir), "GetTempPathW returned %lu\n", Length);
    StringCchPrintfW(TempDir + Length, ARRAYSIZE(TempDir) - Length, L"AppxSip_%lu", GetCurrentProcessId());
    ok(CreateDirectoryW(TempDir, NULL), "CreateDirectoryW(%ls) failed with %lu\n", TempDir, GetLastError());

    Success = CryptSIPLoad(&PackageSubject, 0, &Sip[0]) && CryptSIPLoad(&BundleSubject, 0, &Sip[1]);
    ok(Success, "CryptSIPLoad failed with %lx\n", GetLastError());
    CryptAcquireContextW(&KeyProvider, Container, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_DELETEKEYSET);
    if (Success)
    {
        Success = CryptAcquireContextW(&KeyProvider, Container, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_NEWKEYSET);
        ok(Success, "CryptAcquireContextW failed with %lx\n", GetLastError());
    }
    if (Success)
    {
        Success = CryptGenKey(KeyProvider, AT_SIGNATURE, 2048 << 16, &Key);
        ok(Success, "CryptGenKey failed with %lx\n", GetLastError());
        Success = CertStrToNameW(X509_ASN_ENCODING, WIDEN(PUBLISHER), CERT_X500_NAME_STR, NULL, NameData, &Name.cbData, NULL);
        ok(Success, "CertStrToNameW failed with %lx\n", GetLastError());
        Cert = CertCreateSelfSignCertificate(KeyProvider, &Name, 0, &KeyInfo, &Algorithm, NULL, NULL, NULL);
        ok(Cert != NULL, "CertCreateSelfSignCertificate failed with %lx\n", GetLastError());
        for (Case = 0; Cert && Case < ARRAYSIZE(Cases); Case++)
        {
            winetest_push_context("%s", Cases[Case].Name);
            TestCase(Case, &Sip[Cases[Case].Bundle], KeyProvider, Cert);
            winetest_pop_context();
        }
        if (Cert)
        {
            TestProgram(KeyProvider, Cert);
            CertFreeCertificateContext(Cert);
        }
        if (Key)
            CryptDestroyKey(Key);
        CryptReleaseContext(KeyProvider, 0);
        CryptAcquireContextW(&KeyProvider, Container, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_DELETEKEYSET);
    }

    ok(RemoveDirectoryW(TempDir), "RemoveDirectoryW(%ls) failed with %lu\n", TempDir, GetLastError());
    CryptReleaseContext(Provider, 0);
}
