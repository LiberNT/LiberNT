/*
 * PROJECT:     LiberNT app package signatures
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Subject interface package for the signature of MSIX packages and bundles
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxsip.h"
#include <wintrust.h>
#include <mssip.h>

#define NDEBUG
#include <debug.h>

#define SIGNATURE_MAGIC "PKCX"
#define DIGEST_MAGIC "APPX"
#define TAG_SIZE 4
#define HASH_MAXIMUM_SIZE 64
#define MESSAGE_ENCODING (X509_ASN_ENCODING | PKCS_7_ASN_ENCODING)

typedef struct _APPX_SUBJECT_TYPE
{
    GUID Subject;
    PCWSTR Extensions[2];
    APPX_PART Manifest;
} APPX_SUBJECT_TYPE, *PAPPX_SUBJECT_TYPE;

static const APPX_SUBJECT_TYPE PackageType =
{
    { 0x0AC5DF4B, 0xCE07, 0x4DE2, { 0xB7, 0x6E, 0x23, 0xC8, 0x39, 0xA0, 0x9F, 0xD1 } },
    { L".msix", L".appx" },
    AppxPartManifest
};

static const APPX_SUBJECT_TYPE BundleType =
{
    { 0x0F5F58B3, 0xAADE, 0x4B9A, { 0xA4, 0x34, 0x95, 0x74, 0x2D, 0x92, 0xEC, 0xEB } },
    { L".msixbundle", L".appxbundle" },
    AppxPartBundleManifest
};

static
BOOL
OpenFileOfType(
    _In_ const APPX_SUBJECT_TYPE *Type,
    _In_opt_ PCWSTR Name,
    _In_opt_ HANDLE Handle,
    _Out_ PAPPX_PACKAGE Package)
{
    PCWSTR Extension = Name ? wcsrchr(Name, L'.') : NULL;
    HANDLE File = Handle;
    DWORD Error;

    if (!Extension || (_wcsicmp(Extension, Type->Extensions[0]) && _wcsicmp(Extension, Type->Extensions[1])))
    {
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }
    if (!File || File == INVALID_HANDLE_VALUE)
    {
        File = CreateFileW(Name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File == INVALID_HANDLE_VALUE)
            return FALSE;
    }
    if (AppxOpenPackage(File, Package))
    {
        if (Package->Parts[Type->Manifest].Present && Package->Parts[AppxPartBlockMap].Present &&
            Package->Parts[AppxPartContentTypes].Present)
        {
            return TRUE;
        }
        AppxClosePackage(Package);
        SetLastError(ERROR_BAD_FORMAT);
    }
    Error = GetLastError();
    if (File != Handle)
        CloseHandle(File);
    SetLastError(Error);
    return FALSE;
}

static
VOID
ClosePackageFile(
    _In_opt_ HANDLE Handle,
    _Inout_ PAPPX_PACKAGE Package)
{
    DWORD Error = GetLastError();

    AppxClosePackage(Package);
    if (Package->File != Handle)
        CloseHandle(Package->File);
    SetLastError(Error);
}

static
BOOL
OpenSubject(
    _In_ const APPX_SUBJECT_TYPE *Type,
    _In_opt_ const SIP_SUBJECTINFO *Subject,
    _Out_ PAPPX_PACKAGE Package)
{
    if (!Subject || !Subject->pgSubjectType || !IsEqualGUID(Subject->pgSubjectType, &Type->Subject))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return OpenFileOfType(Type, Subject->pwsFileName, Subject->hFile, Package);
}

static
BOOL
ReadMessage(
    _In_ const APPX_PACKAGE *Package,
    _Outptr_result_bytebuffer_(*Size) PBYTE *Data,
    _Out_ PULONG Size)
{
    HCRYPTMSG Message;
    DWORD Error = ERROR_BAD_FORMAT;

    if (!AppxReadSignature(Package, Data, Size))
        return FALSE;
    if (*Size > TAG_SIZE && !memcmp(*Data, SIGNATURE_MAGIC, TAG_SIZE))
    {
        Message = CryptMsgOpenToDecode(MESSAGE_ENCODING, 0, 0, 0, NULL, NULL);
        Error = Message && CryptMsgUpdate(Message, *Data + TAG_SIZE, *Size - TAG_SIZE, TRUE) ? ERROR_SUCCESS : GetLastError();
        if (Message)
            CryptMsgClose(Message);
    }
    if (Error == ERROR_SUCCESS)
        return TRUE;
    HeapFree(GetProcessHeap(), 0, *Data);
    SetLastError(Error);
    return FALSE;
}

/* TODO: refuse forbidden paths, a file that the block map does not list, and a publisher that is not the signer */
static
BOOL
IsFileOfType(
    _In_ const APPX_SUBJECT_TYPE *Type,
    _In_opt_ PCWSTR Name,
    _Out_ GUID *Subject)
{
    APPX_PACKAGE Package;
    PBYTE Data;
    ULONG Size;
    BOOL Success = TRUE;

    if (!Subject)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!OpenFileOfType(Type, Name, NULL, &Package))
        return FALSE;
    if (Package.Parts[AppxPartSignature].Present)
    {
        Success = ReadMessage(&Package, &Data, &Size);
        if (Success)
            HeapFree(GetProcessHeap(), 0, Data);
    }
    ClosePackageFile(NULL, &Package);
    if (Success)
        *Subject = Type->Subject;
    return Success;
}

static
BOOL
GetSignature(
    _In_ const APPX_SUBJECT_TYPE *Type,
    _In_ SIP_SUBJECTINFO *Subject,
    _Out_ DWORD *Encoding,
    _In_ DWORD Index,
    _Inout_ DWORD *MessageSize,
    _Out_writes_bytes_opt_(*MessageSize) BYTE *Message)
{
    APPX_PACKAGE Package;
    PBYTE Data;
    ULONG Size;
    DWORD Error = ERROR_SUCCESS;

    if (!Encoding || !MessageSize)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!OpenSubject(Type, Subject, &Package))
        return FALSE;
    if (!Package.Parts[AppxPartSignature].Present)
    {
        Error = ERROR_INVALID_PARAMETER;
    }
    else if (Index)
    {
        Error = CRYPT_E_NO_MATCH;
    }
    else if (!ReadMessage(&Package, &Data, &Size))
    {
        Error = GetLastError();
    }
    else
    {
        Size -= TAG_SIZE;
        if (Message && *MessageSize < Size)
            Error = ERROR_INSUFFICIENT_BUFFER;
        else if (Message)
            CopyMemory(Message, Data + TAG_SIZE, Size);
        *MessageSize = Size;
        *Encoding = MESSAGE_ENCODING;
        HeapFree(GetProcessHeap(), 0, Data);
    }
    ClosePackageFile(Subject->hFile, &Package);
    if (Error != ERROR_SUCCESS)
        SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

static
BOOL
HashDirectory(
    _In_ const APPX_PACKAGE *Package,
    _In_ HCRYPTHASH Hash)
{
    const APPX_ENTRY *Entry = &Package->Parts[AppxPartSignature];
    BYTE Tail[APPX_TAIL_SIZE];

    ASSERT(Entry->RecordOffset + Entry->RecordSize == Package->DirectorySize);
    AppxUnsignedTail(Package, Tail);
    return CryptHashData(Hash, Package->Directory, Entry->RecordOffset, 0) &&
           CryptHashData(Hash, Tail, sizeof(Tail), 0);
}

static
BOOL
CheckDigest(
    _In_ const APPX_PACKAGE *Package,
    _In_ HCRYPTPROV Provider,
    _In_ ALG_ID Algorithm,
    _In_ BOOL Directory,
    _In_reads_bytes_(Size) const BYTE *Expected,
    _In_ DWORD Size)
{
    BYTE Value[HASH_MAXIMUM_SIZE];
    DWORD ValueSize = sizeof(Value), Error;
    HCRYPTHASH Hash;
    BOOL Success;

    if (!CryptCreateHash(Provider, Algorithm, 0, 0, &Hash))
        return FALSE;
    Success = (Directory ? HashDirectory(Package, Hash)
                         : AppxHashRange(Package->File, Package->Parts[AppxPartSignature].HeaderOffset, Hash)) &&
              CryptGetHashParam(Hash, HP_HASHVAL, Value, &ValueSize, 0);
    if (Success && (ValueSize != Size || memcmp(Value, Expected, Size)))
    {
        SetLastError(TRUST_E_BAD_DIGEST);
        Success = FALSE;
    }
    Error = GetLastError();
    CryptDestroyHash(Hash);
    SetLastError(Error);
    return Success;
}

/* The digests of the parts have to be there, but Windows does not compare them: the first digest covers the same bytes */
static
BOOL
HasDigestTags(
    _In_ const CRYPT_HASH_BLOB *Blob,
    _In_ DWORD HashSize)
{
    static const PCSTR Tags[] = { "AXPC", "AXCD", "AXCT", "AXBM", "AXCI" };
    const DWORD Required = ARRAYSIZE(Tags) - 1, Size = TAG_SIZE + HashSize;
    DWORD Index, Count;

    if (!Blob->pbData || Blob->cbData < TAG_SIZE || memcmp(Blob->pbData, DIGEST_MAGIC, TAG_SIZE))
        return FALSE;
    Count = (Blob->cbData - TAG_SIZE) / Size;
    if (Count < Required || Count > ARRAYSIZE(Tags))
        return FALSE;
    for (Index = 0; Index < Count; Index++)
    {
        if (memcmp(Blob->pbData + TAG_SIZE + Index * Size, Tags[Index], TAG_SIZE))
            return FALSE;
    }
    return TRUE;
}

static
BOOL
VerifyDigests(
    _In_ const APPX_PACKAGE *Package,
    _In_ const SIP_INDIRECT_DATA *Data)
{
    const BYTE *First = Data->Digest.pbData + 2 * TAG_SIZE;
    const ALG_ID Algorithm = Data->DigestAlgorithm.pszObjId ? CertOIDToAlgId(Data->DigestAlgorithm.pszObjId) : 0;
    HCRYPTPROV Provider;
    DWORD Size, Error;
    BOOL Success;

    switch (Algorithm)
    {
        case CALG_SHA_256: Size = 32; break;
        case CALG_SHA_384: Size = 48; break;
        case CALG_SHA_512: Size = 64; break;
        default: Size = 0; break;
    }
    if (!Size || !HasDigestTags(&Data->Digest, Size) || !Package->Canonical || !Package->Parts[AppxPartSignature].Present)
    {
        SetLastError(TRUST_E_BAD_DIGEST);
        return FALSE;
    }
    if (!AppxSignatureIsLast(Package))
        return FALSE;
    if (!CryptAcquireContextW(&Provider, NULL, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_VERIFYCONTEXT))
        return FALSE;
    Success = CheckDigest(Package, Provider, Algorithm, TRUE, First + Size + TAG_SIZE, Size) &&
              CheckDigest(Package, Provider, Algorithm, FALSE, First, Size);
    Error = GetLastError();
    CryptReleaseContext(Provider, 0);
    SetLastError(Error);
    return Success;
}

static
BOOL
VerifySubject(
    _In_ const APPX_SUBJECT_TYPE *Type,
    _In_ SIP_SUBJECTINFO *Subject,
    _In_ SIP_INDIRECT_DATA *Data)
{
    APPX_PACKAGE Package;
    BOOL Success;

    if (!Data)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!OpenSubject(Type, Subject, &Package))
        return FALSE;
    Success = VerifyDigests(&Package, Data);
    ClosePackageFile(Subject->hFile, &Package);
    return Success;
}

static
BOOL
NotImplemented(VOID)
{
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

/* TODO: write, create and remove signatures */
#define DEFINE_SIP(Prefix, Type) \
BOOL WINAPI Prefix##GetSignedDataMsg(SIP_SUBJECTINFO *Subject, DWORD *Encoding, DWORD Index, DWORD *MessageSize, BYTE *Message) \
{ \
    return GetSignature(&Type, Subject, Encoding, Index, MessageSize, Message); \
} \
BOOL WINAPI Prefix##VerifyIndirectData(SIP_SUBJECTINFO *Subject, SIP_INDIRECT_DATA *Data) \
{ \
    return VerifySubject(&Type, Subject, Data); \
} \
BOOL WINAPI Prefix##PutSignedDataMsg(SIP_SUBJECTINFO *Subject, DWORD Encoding, DWORD *Index, DWORD MessageSize, BYTE *Message) \
{ \
    return NotImplemented(); \
} \
BOOL WINAPI Prefix##CreateIndirectData(SIP_SUBJECTINFO *Subject, DWORD *DataSize, SIP_INDIRECT_DATA *Data) \
{ \
    return NotImplemented(); \
} \
BOOL WINAPI Prefix##RemoveSignedDataMsg(SIP_SUBJECTINFO *Subject, DWORD Index) \
{ \
    return NotImplemented(); \
} \
BOOL WINAPI Prefix##IsFileSupportedName(WCHAR *Name, GUID *Subject) \
{ \
    return IsFileOfType(&Type, Name, Subject); \
}

DEFINE_SIP(AppxSip, PackageType)
DEFINE_SIP(AppxBundleSip, BundleType)

#define PROVIDER(Prefix, Type) \
{ \
    sizeof(SIP_ADD_NEWPROVIDER), (GUID *)&Type.Subject, L"appxsip.dll", NULL, NULL, \
    L## #Prefix L"GetSignedDataMsg", L## #Prefix L"PutSignedDataMsg", L## #Prefix L"CreateIndirectData", \
    L## #Prefix L"VerifyIndirectData", L## #Prefix L"RemoveSignedDataMsg", L## #Prefix L"IsFileSupportedName", NULL \
}

HRESULT
WINAPI
DllRegisterServer(VOID)
{
    SIP_ADD_NEWPROVIDER Providers[] = { PROVIDER(AppxSip, PackageType), PROVIDER(AppxBundleSip, BundleType) };

    if (!CryptSIPAddProvider(&Providers[0]) || !CryptSIPAddProvider(&Providers[1]))
        return HRESULT_FROM_WIN32(GetLastError());
    return S_OK;
}

HRESULT
WINAPI
DllUnregisterServer(VOID)
{
    HRESULT Result = S_OK;

    if (!CryptSIPRemoveProvider((GUID *)&PackageType.Subject))
        Result = HRESULT_FROM_WIN32(GetLastError());
    if (!CryptSIPRemoveProvider((GUID *)&BundleType.Subject))
        Result = HRESULT_FROM_WIN32(GetLastError());
    return Result;
}
