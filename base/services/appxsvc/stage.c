/*
 * PROJECT:     LiberNT AppX Deployment Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verifies packages, extracts them and removes their files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define WIN32_NO_STATUS
#include <assert.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <objbase.h>
#include <strsafe.h>
#include <sddl.h>
#include <wintrust.h>
#include <softpub.h>
#include <mscat.h>
#include <mssip.h>
#include <bcrypt.h>
#include <knownfolders.h>
#include <shlobj.h>
#include <appxindex.h>
#include <appxpackage.h>
#include "stage.h"
#define NTOS_MODE_USER
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>

/* Only the system writes. Users read and start what is in a package, but do not list the packages. */
#define TRUSTED_INSTALLER L"S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464"
#define SYSTEM_SDDL L"O:SYG:SYD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;" TRUSTED_INSTALLER L")"
#define PACKAGES_SDDL SYSTEM_SDDL L"(A;;0x1200a9;;;BA)"
/* TODO: Windows 11 lets only a process with the identity of the package start its programs */
#define PACKAGE_SDDL SYSTEM_SDDL L"(A;OICI;0x1200a9;;;BA)(A;OICI;0x1200a9;;;BU)(A;OICI;0x1200a9;;;AC)"

#define DELETED_FOLDER L"Deleted"
#define FILE_CONTENT_TYPES L"[Content_Types].xml"
#define COPY_SIZE (16 * APPX_BLOCK_SIZE)
#define MANIFEST_MAX_SIZE (16 * 1024 * 1024)
#define CLUSTER_ESTIMATE 4096

/* The digests of a package signature: a magic, then a tag and a hash for each part, the block map being the fourth */
#define DIGEST_MAGIC "APPX"
#define DIGEST_BLOCK_MAP "AXBM"
#define DIGEST_TAG_SIZE 4
#define DIGEST_BLOCK_MAP_INDEX 3

#if defined(_M_AMD64)
#define NATIVE_ARCHITECTURE L"x64"
#elif defined(_M_ARM64)
#define NATIVE_ARCHITECTURE L"arm64"
#elif defined(_M_ARM)
#define NATIVE_ARCHITECTURE L"arm"
#else
#define NATIVE_ARCHITECTURE L"x86"
#endif

static const GUID PackageSubject = { 0x0AC5DF4B, 0xCE07, 0x4DE2, { 0xB7, 0x6E, 0x23, 0xC8, 0x39, 0xA0, 0x9F, 0xD1 } };
static const GUID BundleSubject = { 0x0F5F58B3, 0xAADE, 0x4B9A, { 0xA4, 0x34, 0x95, 0x74, 0x2D, 0x92, 0xEC, 0xEB } };

typedef struct _DELETED_ITEM
{
    LIST_ENTRY Entry;
    WCHAR Path[ANYSIZE_ARRAY];
} DELETED_ITEM, *PDELETED_ITEM;

static SRWLOCK DeletedLock = SRWLOCK_INIT;
static LIST_ENTRY DeletedItems = { &DeletedItems, &DeletedItems };
static BOOL Deleting;

typedef struct _APPX_SIGNED_FILE
{
    HANDLE File;
    PAPPX_PACKAGE Package;
    PWSTR Signer;
    BYTE BlockMapHash[APPX_BLOCK_MAP_HASH_SIZE];
} APPX_SIGNED_FILE, *PAPPX_SIGNED_FILE;

typedef struct _APPX_SOURCE
{
    /* The file of the caller, who can still change it after it was verified */
    APPX_SIGNED_FILE Outer;
    /* A copy of the package to install, that only the system can write. All that is installed comes from it. */
    APPX_SIGNED_FILE Inner;
    PBYTE Manifest;
    DWORD ManifestSize;
} APPX_SOURCE;

static
PVOID
Allocate(
    _In_ SIZE_T Size)
{
    return HeapAlloc(GetProcessHeap(), 0, Size);
}

static
VOID
Free(
    _In_opt_ PVOID Memory)
{
    HeapFree(GetProcessHeap(), 0, Memory);
}

static
HRESULT
ErrorResult(VOID)
{
    DWORD Error = GetLastError();

    return Error ? HRESULT_FROM_WIN32(Error) : E_FAIL;
}

static
PCWSTR
PlainPath(
    _In_ PCWSTR Path)
{
    return !wcsncmp(Path, L"\\\\?\\", 4) ? Path + 4 : Path;
}

LONG
AppxDeleteOpenFile(
    _In_ HANDLE File)
{
    FILE_DISPOSITION_INFO_EX Now = { FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS };
    FILE_DISPOSITION_INFO Disposition = { TRUE };

    if (SetFileInformationByHandle(File, FileDispositionInfoEx, &Now, sizeof(Now)))
        return ERROR_SUCCESS;
    /* Only NTFS frees the name while others have the file open */
    return SetFileInformationByHandle(File, FileDispositionInfo, &Disposition, sizeof(Disposition)) ? ERROR_SUCCESS : GetLastError();
}

/* On NTFS, does not wait for a user who holds an oplock on the file */
static
BOOL
DeleteWithoutWaiting(
    _In_ PCWSTR Path)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Block;
    UNICODE_STRING Name;
    NTSTATUS Status;
    HANDLE File;
    LONG Error;

    if (!RtlDosPathNameToNtPathName_U(Path, &Name, NULL, NULL))
    {
        SetLastError(ERROR_INVALID_NAME);
        return FALSE;
    }
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&File, DELETE | SYNCHRONIZE, &Attributes, &Block, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_OPEN_REPARSE_POINT | FILE_COMPLETE_IF_OPLOCKED | FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    RtlFreeUnicodeString(&Name);
    if (!NT_SUCCESS(Status))
    {
        SetLastError(RtlNtStatusToDosError(Status));
        return FALSE;
    }
    Error = AppxDeleteOpenFile(File);
    NtClose(File);
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

/* Empties the tree without recursion, which its depth could exhaust, and removes a link instead of following it */
static
HRESULT
DeleteTreeAt(
    _Inout_updates_(APPX_PATH_SIZE) PWSTR Path,
    _In_ BOOL Wait)
{
    const SIZE_T Root = wcslen(Path);
    WIN32_FIND_DATAW Data;
    HRESULT hr = S_OK;
    SIZE_T Length;
    BOOL Entered;
    HANDLE Find;

    Data.dwFileAttributes = GetFileAttributesW(Path);
    if (Data.dwFileAttributes == INVALID_FILE_ATTRIBUTES)
        return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND ? S_OK : ErrorResult();
    if (Data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
        return RemoveDirectoryW(Path) ? S_OK : ErrorResult();

    for (;;)
    {
        Length = wcslen(Path);
        assert(Length >= Root);
        hr = StringCchCatW(Path, APPX_PATH_SIZE, L"\\*");
        if (FAILED(hr))
            return hr;
        Find = FindFirstFileW(Path, &Data);
        Path[Length] = UNICODE_NULL;
        if (Find == INVALID_HANDLE_VALUE)
            return ErrorResult();
        Entered = FALSE;
        do
        {
            if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
                continue;
            hr = StringCchCatW(Path, APPX_PATH_SIZE, L"\\");
            if (SUCCEEDED(hr))
                hr = StringCchCatW(Path, APPX_PATH_SIZE, Data.cFileName);
            if (FAILED(hr))
                break;
            if (Data.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
                SetFileAttributesW(Path, Data.dwFileAttributes & ~FILE_ATTRIBUTE_READONLY);
            if ((Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(Data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
            {
                Entered = TRUE;
                break;
            }
            if (!((Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(Path) :
                  Wait ? DeleteFileW(Path) : DeleteWithoutWaiting(Path)))
                hr = ErrorResult();
            Path[Length] = UNICODE_NULL;
        } while (SUCCEEDED(hr) && FindNextFileW(Find, &Data));
        FindClose(Find);
        if (FAILED(hr))
            return hr;
        if (Entered)
            continue;
        if (!RemoveDirectoryW(Path))
            return ErrorResult();
        if (Length == Root)
            return S_OK;
        *wcsrchr(Path, L'\\') = UNICODE_NULL;
    }
}

static
HRESULT
DeleteTree(
    _In_ PCWSTR Path,
    _In_ BOOL Wait)
{
    HRESULT hr;
    PWSTR Copy;

    Copy = Allocate(APPX_PATH_SIZE * sizeof(WCHAR));
    if (!Copy)
        return E_OUTOFMEMORY;
    hr = StringCchCopyW(Copy, APPX_PATH_SIZE, Path);
    if (SUCCEEDED(hr))
        hr = DeleteTreeAt(Copy, Wait);
    Free(Copy);
    return hr;
}

HRESULT
AppxDeleteTree(
    _In_ PCWSTR Path)
{
    return DeleteTree(Path, TRUE);
}

static
DWORD
WINAPI
DeleteFolders(
    _In_ PVOID Context)
{
    PDELETED_ITEM Item;
    DWORD Attributes;

    UNREFERENCED_PARAMETER(Context);

    AcquireSRWLockExclusive(&DeletedLock);
    while (!IsListEmpty(&DeletedItems))
    {
        Item = CONTAINING_RECORD(RemoveHeadList(&DeletedItems), DELETED_ITEM, Entry);
        ReleaseSRWLockExclusive(&DeletedLock);
        Attributes = GetFileAttributesW(Item->Path);
        if (Attributes != INVALID_FILE_ATTRIBUTES &&
            !((Attributes & FILE_ATTRIBUTE_DIRECTORY) ? SUCCEEDED(DeleteTree(Item->Path, FALSE)) : DeleteFileW(Item->Path)))
        {
            DbgPrint("AppXSvc: %S was not deleted completely\n", Item->Path);
        }
        Free(Item);
        AcquireSRWLockExclusive(&DeletedLock);
    }
    Deleting = FALSE;
    ReleaseSRWLockExclusive(&DeletedLock);
    return 0;
}

/*
 * One thread deletes all. On NTFS it does not wait for users who have files open. At the first file that cannot be deleted, for
 * example a running program, it leaves the rest of the package until the next start of the service.
 */
static
VOID
DeleteLater(
    _In_ PCWSTR Path)
{
    const SIZE_T Size = (wcslen(Path) + 1) * sizeof(WCHAR);
    PDELETED_ITEM Item = Allocate(FIELD_OFFSET(DELETED_ITEM, Path) + Size);

    if (!Item)
        return;
    CopyMemory(Item->Path, Path, Size);
    AcquireSRWLockExclusive(&DeletedLock);
    InsertTailList(&DeletedItems, &Item->Entry);
    if (!Deleting)
        Deleting = QueueUserWorkItem(DeleteFolders, NULL, WT_EXECUTELONGFUNCTION);
    ReleaseSRWLockExclusive(&DeletedLock);
}

HRESULT
AppxStageGetPath(
    _In_opt_ PCWSTR FullName,
    _Out_writes_(Size) PWSTR Path,
    _In_ SIZE_T Size)
{
    PWSTR ProgramFiles;
    HRESULT hr;

    assert(!FullName || (*FullName && !wcspbrk(FullName, L"\\/")));
    hr = SHGetKnownFolderPath(&FOLDERID_ProgramFiles, 0, NULL, &ProgramFiles);
    if (FAILED(hr))
        return hr;
    hr = StringCchPrintfW(Path, Size, L"\\\\?\\%s\\WindowsApps%s%s", ProgramFiles, FullName ? L"\\" : L"", FullName ? FullName : L"");
    CoTaskMemFree(ProgramFiles);
    return hr;
}

/* Fails when the name exists, unless Existing allows a real folder there */
static
HRESULT
CreateSecuredFolder(
    _In_ PCWSTR Path,
    _In_ PCWSTR Sddl,
    _In_ BOOL Existing)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes) };
    DWORD Found;
    HRESULT hr;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Sddl, SDDL_REVISION_1, &Attributes.lpSecurityDescriptor, NULL))
        return ErrorResult();
    hr = CreateDirectoryW(Path, &Attributes) ? S_OK : ErrorResult();
    LocalFree(Attributes.lpSecurityDescriptor);
    if (Existing && hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS))
    {
        Found = GetFileAttributesW(Path);
        if (Found != INVALID_FILE_ATTRIBUTES && (Found & FILE_ATTRIBUTE_DIRECTORY) && !(Found & FILE_ATTRIBUTE_REPARSE_POINT))
            hr = S_OK;
    }
    return hr;
}

/* A new name in the folder for deleted packages, which it creates when needed */
static
HRESULT
NewDeletedName(
    _In_ PCWSTR Name,
    _Outptr_ PWSTR *Path)
{
    WCHAR Packages[MAX_PATH], Unique[40];
    SIZE_T Size;
    HRESULT hr;
    GUID Id;

    *Path = NULL;
    hr = AppxStageGetPath(NULL, Packages, ARRAYSIZE(Packages));
    if (SUCCEEDED(hr))
        hr = CreateSecuredFolder(Packages, PACKAGES_SDDL, TRUE);
    if (SUCCEEDED(hr))
        hr = StringCchCatW(Packages, ARRAYSIZE(Packages), L"\\" DELETED_FOLDER);
    if (SUCCEEDED(hr))
        hr = CreateSecuredFolder(Packages, SYSTEM_SDDL, TRUE);
    if (SUCCEEDED(hr))
        hr = CoCreateGuid(&Id);
    if (FAILED(hr))
        return hr;
    StringFromGUID2(&Id, Unique, ARRAYSIZE(Unique));
    Size = wcslen(Packages) + 1 + wcslen(Name) + wcslen(Unique) + 1;
    *Path = Allocate(Size * sizeof(WCHAR));
    return *Path ? StringCchPrintfW(*Path, Size, L"%s\\%s%s", Packages, Name, Unique) : E_OUTOFMEMORY;
}

static
HRESULT
ReadWholeFile(
    _In_ PAPPX_PACKAGE Package,
    _In_ PCWSTR Name,
    _In_ ULONG MaximumSize,
    _Outptr_result_bytebuffer_(*Size) PBYTE *Data,
    _Out_ PDWORD Size)
{
    const APPX_PACKAGE_FILE *File = AppxPackageFindFile(Package, Name);
    HRESULT hr;

    *Data = NULL;
    *Size = 0;
    if (!File)
        return APPX_E_MISSING_REQUIRED_FILE;
    if (File->Size > MaximumSize)
        return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
    *Data = Allocate((SIZE_T)File->Size + 1);
    if (!*Data)
        return E_OUTOFMEMORY;
    hr = AppxPackageReadFile(Package, File, 0, *Data, (ULONG)File->Size, Size);
    if (SUCCEEDED(hr) && *Size != File->Size)
        hr = APPX_E_CORRUPT_CONTENT;
    if (FAILED(hr))
    {
        Free(*Data);
        *Data = NULL;
    }
    return hr;
}

static
HRESULT
HashData(
    _In_ ALG_ID Algorithm,
    _In_reads_bytes_(DataSize) const BYTE *Data,
    _In_ DWORD DataSize,
    _Out_writes_bytes_(APPX_HASH_MAX) PBYTE Hash,
    _Out_ PDWORD HashSize)
{
    BCRYPT_ALG_HANDLE Provider;

    switch (Algorithm)
    {
        case CALG_SHA_256:
            Provider = BCRYPT_SHA256_ALG_HANDLE;
            *HashSize = 32;
            break;

        case CALG_SHA_384:
            Provider = BCRYPT_SHA384_ALG_HANDLE;
            *HashSize = 48;
            break;

        case CALG_SHA_512:
            Provider = BCRYPT_SHA512_ALG_HANDLE;
            *HashSize = 64;
            break;

        default:
            return TRUST_E_BAD_DIGEST;
    }
    return NT_SUCCESS(BCryptHash(Provider, NULL, 0, (PBYTE)Data, DataSize, Hash, *HashSize)) ? S_OK : E_FAIL;
}

static
HRESULT
CopySigner(
    _In_ PCCERT_CONTEXT Certificate,
    _Outptr_ PWSTR *Signer)
{
    const DWORD Format = CERT_X500_NAME_STR | CERT_NAME_STR_REVERSE_FLAG;
    PCERT_NAME_BLOB Name = &Certificate->pCertInfo->Subject;
    DWORD Length = CertNameToStrW(X509_ASN_ENCODING, Name, Format, NULL, 0);

    *Signer = Allocate(Length * sizeof(WCHAR));
    if (!*Signer)
        return E_OUTOFMEMORY;
    CertNameToStrW(X509_ASN_ENCODING, Name, Format, *Signer, Length);
    /* A name that holds a null character would pass for its beginning */
    return **Signer && wcslen(*Signer) + 1 == Length ? S_OK : TRUST_E_NO_SIGNER_CERT;
}

/* Windows 11 reports a package that cannot be read as invalid data */
static
HRESULT
OpenPackage(
    _In_ HANDLE File,
    _In_ BOOL Bundle,
    _Outptr_ PAPPX_PACKAGE *Package)
{
    HRESULT hr = AppxPackageOpenHandle(File, Bundle, Package);

    return hr == APPX_E_CORRUPT_CONTENT ? HRESULT_FROM_WIN32(ERROR_INVALID_DATA) : hr;
}

/* The provider of the signature leaves the digest of the block map unchecked */
static
HRESULT
CheckBlockMap(
    _Inout_ PAPPX_SIGNED_FILE Signed,
    _In_ const SIP_INDIRECT_DATA *Indirect)
{
    const ALG_ID Algorithm = Indirect->DigestAlgorithm.pszObjId ? CertOIDToAlgId(Indirect->DigestAlgorithm.pszObjId) : 0;
    const BYTE *Tag;
    BYTE Hash[APPX_HASH_MAX];
    DWORD Size, HashSize;
    PBYTE Data;
    HRESULT hr;

    hr = ReadWholeFile(Signed->Package, APPX_FILE_BLOCK_MAP, MAXLONG, &Data, &Size);
    if (FAILED(hr))
        return hr;
    hr = HashData(CALG_SHA_256, Data, Size, Signed->BlockMapHash, &HashSize);
    if (SUCCEEDED(hr))
        hr = HashData(Algorithm, Data, Size, Hash, &HashSize);
    Free(Data);
    if (FAILED(hr))
        return hr;

    if (Indirect->Digest.cbData < DIGEST_TAG_SIZE + (DIGEST_BLOCK_MAP_INDEX + 1) * (DIGEST_TAG_SIZE + HashSize) ||
        memcmp(Indirect->Digest.pbData, DIGEST_MAGIC, DIGEST_TAG_SIZE))
    {
        return TRUST_E_BAD_DIGEST;
    }
    Tag = Indirect->Digest.pbData + DIGEST_TAG_SIZE + DIGEST_BLOCK_MAP_INDEX * (DIGEST_TAG_SIZE + HashSize);
    if (memcmp(Tag, DIGEST_BLOCK_MAP, DIGEST_TAG_SIZE) || memcmp(Tag + DIGEST_TAG_SIZE, Hash, HashSize))
        return TRUST_E_BAD_DIGEST;
    return S_OK;
}

/* The subject type is imposed: a signed program can hide a package in it, and would pass as a program */
static
HRESULT
CheckSignature(
    _Inout_ PAPPX_SIGNED_FILE Signed,
    _In_ BOOL Bundle)
{
    GUID Subject = Bundle ? BundleSubject : PackageSubject, Action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_FILE_INFO File = { sizeof(File) };
    WINTRUST_DATA Trust = { sizeof(Trust) };
    CRYPT_PROVIDER_DATA *State;
    CRYPT_PROVIDER_SGNR *Signer;
    CRYPT_PROVIDER_CERT *Certificate;
    HRESULT hr;

    /* The name only gives the type, the file is read through the handle */
    File.pcwszFilePath = Bundle ? L"package.msixbundle" : L"package.msix";
    File.hFile = Signed->File;
    File.pgKnownSubject = &Subject;
    Trust.dwUIChoice = WTD_UI_NONE;
    Trust.fdwRevocationChecks = WTD_REVOKE_NONE;
    Trust.dwUnionChoice = WTD_CHOICE_FILE;
    Trust.pFile = &File;
    Trust.dwStateAction = WTD_STATEACTION_VERIFY;
    Trust.dwProvFlags = WTD_REVOCATION_CHECK_NONE | WTD_CACHE_ONLY_URL_RETRIEVAL;
    hr = WinVerifyTrust(INVALID_HANDLE_VALUE, &Action, &Trust);
    /* Success is 0 only */
    if (hr > 0)
        hr = TRUST_E_FAIL;
    if (hr == S_OK)
    {
        State = WTHelperProvDataFromStateData(Trust.hWVTStateData);
        Signer = State ? WTHelperGetProvSignerFromChain(State, 0, FALSE, 0) : NULL;
        Certificate = Signer ? WTHelperGetProvCertFromChain(Signer, 0) : NULL;
        if (!Certificate || !State->pPDSip || !State->pPDSip->psIndirectData)
            hr = TRUST_E_FAIL;
        if (SUCCEEDED(hr))
            hr = OpenPackage(Signed->File, Bundle, &Signed->Package);
        if (SUCCEEDED(hr))
            hr = CheckBlockMap(Signed, State->pPDSip->psIndirectData);
        if (SUCCEEDED(hr))
            hr = CopySigner(Certificate->pCert, &Signed->Signer);
    }
    Trust.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(INVALID_HANDLE_VALUE, &Action, &Trust);
    return hr;
}

static
HRESULT
ReadAllFiles(
    _In_ PAPPX_PACKAGE Package)
{
    const APPX_PACKAGE_FILE *File;
    ULONGLONG Offset;
    ULONG Index, Read;
    HRESULT hr = S_OK;
    PBYTE Buffer;

    Buffer = Allocate(COPY_SIZE);
    if (!Buffer)
        return E_OUTOFMEMORY;
    for (Index = 0; SUCCEEDED(hr) && Index < AppxPackageCountFiles(Package); Index++)
    {
        File = AppxPackageGetFile(Package, Index);
        for (Offset = 0; SUCCEEDED(hr) && File->Map && Offset < File->Size; Offset += Read)
            hr = AppxPackageReadFile(Package, File, Offset, Buffer, COPY_SIZE, &Read);
    }
    Free(Buffer);
    return hr;
}

/* The errors of the package reader are reported as they are, others below the one for a package that does not open */
static
HRESULT
ReaderError(
    _In_ HRESULT Error,
    _Out_ HRESULT *Detail)
{
    assert(FAILED(Error));
    *Detail = Error;
    if (Error == E_OUTOFMEMORY)
        return HRESULT_FROM_WIN32(ERROR_INSTALL_FAILED);
    if (Error == HRESULT_FROM_WIN32(ERROR_DISK_FULL))
        return HRESULT_FROM_WIN32(ERROR_INSTALL_OUT_OF_DISK_SPACE);
    return HRESULT_FACILITY(Error) == HRESULT_FACILITY(APPX_E_CORRUPT_CONTENT) ? Error : HRESULT_FROM_WIN32(ERROR_INSTALL_OPEN_PACKAGE_FAILED);
}

/* Only chooses the error of a package that is refused, by reading what is wrong with it */
static
HRESULT
ExplainRefusal(
    _In_ HANDLE File,
    _In_ BOOL Bundle,
    _In_ HRESULT Error,
    _Out_ HRESULT *Detail)
{
    PAPPX_PACKAGE Package;
    HRESULT hr;

    *Detail = Error;
    if (Error != TRUST_E_BAD_DIGEST && Error != TRUST_E_SUBJECT_FORM_UNKNOWN)
        return HRESULT_FACILITY(Error) == FACILITY_CERT ? Error : ReaderError(Error, Detail);
    hr = OpenPackage(File, Bundle, &Package);
    if (FAILED(hr))
        return ReaderError(hr, Detail);
    if (Error == TRUST_E_BAD_DIGEST)
        hr = ReadAllFiles(Package);
    AppxPackageRelease(Package);
    if (FAILED(hr))
        return ReaderError(hr, Detail);
    if (Error == TRUST_E_SUBJECT_FORM_UNKNOWN)
        return *Detail = TRUST_E_NOSIGNATURE;
    return HRESULT_FROM_WIN32(ERROR_INSTALL_OPEN_PACKAGE_FAILED);
}

static
VOID
CloseSignedFile(
    _Inout_ PAPPX_SIGNED_FILE Signed)
{
    AppxPackageRelease(Signed->Package);
    Free(Signed->Signer);
    if (Signed->File)
        CloseHandle(Signed->File);
}

static
HRESULT
OpenAsCaller(
    _In_ HANDLE Token,
    _In_ PCWSTR Path,
    _Out_ PHANDLE File)
{
    HRESULT hr = S_OK;

    *File = NULL;
    if (!ImpersonateLoggedOnUser(Token))
        return ErrorResult();
    *File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
    if (*File == INVALID_HANDLE_VALUE)
    {
        hr = ErrorResult();
        *File = NULL;
    }
    if (!RevertToSelf())
        TerminateProcess(GetCurrentProcess(), GetLastError());
    if (SUCCEEDED(hr) && GetFileType(*File) != FILE_TYPE_DISK)
    {
        CloseHandle(*File);
        *File = NULL;
        hr = HRESULT_FROM_WIN32(ERROR_BAD_FILE_TYPE);
    }
    return hr;
}

static
ULONG
RankArchitecture(
    _In_ PCWSTR Architecture)
{
    if (!wcscmp(Architecture, NATIVE_ARCHITECTURE))
        return 3;
    if (!wcscmp(Architecture, L"neutral"))
        return 2;
    return AppxIsArchitectureSupported(Architecture) ? 1 : 0;
}

/* TODO: resource packages, which hold the files of one language or one scale */
static
const APPX_PACKAGE_FILE *
ChoosePackage(
    _In_ PAPPX_PACKAGE Bundle)
{
    const APPX_BUNDLE_MANIFEST *Manifest = AppxPackageGetBundleManifest(Bundle);
    const APPX_BUNDLE_PACKAGE *Best = NULL, *Package;
    ULONG Index, Rank, BestRank = 0;

    for (Index = 0; Index < Manifest->PackageCount; Index++)
    {
        Package = &Manifest->Packages[Index];
        if (Package->Resource)
            continue;
        Rank = RankArchitecture(Package->Identity.Architecture);
        if (Rank && (Rank > BestRank || (Rank == BestRank && Package->Identity.Version > Best->Identity.Version)))
        {
            Best = Package;
            BestRank = Rank;
        }
    }
    return Best ? AppxPackageFindFile(Bundle, Best->FileName) : NULL;
}

static
HRESULT
CheckSpace(
    _In_ ULONGLONG Needed)
{
    WCHAR Folder[MAX_PATH];
    ULARGE_INTEGER Available;
    HRESULT hr;

    hr = AppxStageGetPath(NULL, Folder, ARRAYSIZE(Folder));
    if (FAILED(hr))
        return hr;
    if (!GetDiskFreeSpaceExW(Folder, &Available, NULL, NULL))
        return ErrorResult();
    return Available.QuadPart < Needed ? HRESULT_FROM_WIN32(ERROR_DISK_FULL) : S_OK;
}

static
HRESULT
CopyContents(
    _In_ PAPPX_PACKAGE Package,
    _In_ const APPX_PACKAGE_FILE *File,
    _In_ HANDLE Target,
    _Out_writes_bytes_(COPY_SIZE) PBYTE Buffer)
{
    ULONGLONG Offset;
    DWORD Written;
    HRESULT hr;
    ULONG Read;

    for (Offset = 0; Offset < File->Size; Offset += Read)
    {
        hr = AppxPackageReadFile(Package, File, Offset, Buffer, COPY_SIZE, &Read);
        if (FAILED(hr))
            return hr;
        if (!Read)
            return APPX_E_CORRUPT_CONTENT;
        if (!WriteFile(Target, Buffer, Read, &Written, NULL))
            return ErrorResult();
        if (Written != Read)
            return HRESULT_FROM_WIN32(ERROR_DISK_FULL);
    }
    return S_OK;
}

static
BOOL
IsAnnouncedPackage(
    _In_ const APPX_IDENTITY *Package,
    _In_ const APPX_IDENTITY *Announced)
{
    return !_wcsicmp(Package->Name, Announced->Name) && !wcscmp(Package->Publisher, Announced->Publisher) &&
           Package->Version == Announced->Version && !wcscmp(Package->Architecture, Announced->Architecture) &&
           !_wcsicmp(Package->ResourceId ? Package->ResourceId : L"", Announced->ResourceId ? Announced->ResourceId : L"");
}

static
HRESULT
CopyFileContents(
    _In_ HANDLE File,
    _In_ ULONGLONG Size,
    _In_ HANDLE Target,
    _Out_writes_bytes_(COPY_SIZE) PBYTE Buffer)
{
    OVERLAPPED Position = { 0 };
    DWORD Read, Written;
    ULONGLONG Offset;

    for (Offset = 0; Offset < Size; Offset += Read)
    {
        Position.Offset = (DWORD)Offset;
        Position.OffsetHigh = (DWORD)(Offset >> 32);
        if (!ReadFile(File, Buffer, (DWORD)min(COPY_SIZE, Size - Offset), &Read, &Position))
            return ErrorResult();
        if (!Read)
            return APPX_E_CORRUPT_CONTENT;
        if (!WriteFile(Target, Buffer, Read, &Written, NULL))
            return ErrorResult();
        if (Written != Read)
            return HRESULT_FROM_WIN32(ERROR_DISK_FULL);
    }
    return S_OK;
}

/* Verifies a copy of the package. The block map of a bundle leaves its packages out, but each has its own signature. */
static
HRESULT
OpenInner(
    _Inout_ PAPPX_SOURCE Source,
    _In_ BOOL Bundle,
    _Out_ HRESULT *Detail)
{
    const APPX_PACKAGE_FILE *File = NULL;
    LARGE_INTEGER Size;
    PBYTE Buffer;
    PWSTR Path;
    HRESULT hr;

    if (Bundle)
    {
        File = ChoosePackage(Source->Outer.Package);
        if (!File || !File->Bundled)
            return *Detail = HRESULT_FROM_WIN32(ERROR_INSTALL_PACKAGE_NOT_FOUND);
        Size.QuadPart = File->Size;
    }
    else if (!GetFileSizeEx(Source->Outer.File, &Size))
    {
        return ReaderError(ErrorResult(), Detail);
    }
    Buffer = Allocate(COPY_SIZE);
    if (!Buffer)
        return ReaderError(E_OUTOFMEMORY, Detail);
    hr = NewDeletedName(L"", &Path);
    if (SUCCEEDED(hr))
        hr = CheckSpace(Size.QuadPart);
    if (SUCCEEDED(hr))
    {
        Source->Inner.File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE | DELETE, 0, NULL, CREATE_NEW,
                                         FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
        if (Source->Inner.File == INVALID_HANDLE_VALUE)
        {
            hr = ErrorResult();
            Source->Inner.File = NULL;
        }
    }
    if (SUCCEEDED(hr))
    {
        hr = File ? CopyContents(Source->Outer.Package, File, Source->Inner.File, Buffer) :
                    CopyFileContents(Source->Outer.File, Size.QuadPart, Source->Inner.File, Buffer);
    }
    Free(Path);
    Free(Buffer);
    if (FAILED(hr))
        return ReaderError(hr, Detail);

    hr = CheckSignature(&Source->Inner, FALSE);
    if (FAILED(hr))
        return ExplainRefusal(Source->Inner.File, FALSE, hr, Detail);
    if (File && !IsAnnouncedPackage(&AppxPackageGetManifest(Source->Inner.Package)->Identity, &File->Bundled->Identity))
        return *Detail = APPX_E_INVALID_MANIFEST;
    if (wcscmp(Source->Inner.Signer, Source->Outer.Signer))
    {
        *Detail = HRESULT_FROM_WIN32(ERROR_BAD_FORMAT);
        return HRESULT_FROM_WIN32(ERROR_INSTALL_FAILED);
    }
    return S_OK;
}

static
BOOL
IsBundleName(
    _In_ PCWSTR Path)
{
    PCWSTR Extension = wcsrchr(Path, L'.');

    return Extension && (!_wcsicmp(Extension, L".msixbundle") || !_wcsicmp(Extension, L".appxbundle"));
}

HRESULT
AppxSourceOpen(
    _In_ HANDLE Token,
    _In_ PCWSTR Path,
    _Outptr_ PAPPX_SOURCE *Source,
    _Out_ HRESULT *Detail)
{
    const BOOL Bundle = IsBundleName(Path);
    PAPPX_SOURCE New;
    HRESULT hr;

    *Source = NULL;
    *Detail = S_OK;
    New = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*New));
    if (!New)
        return ReaderError(E_OUTOFMEMORY, Detail);
    hr = OpenAsCaller(Token, Path, &New->Outer.File);
    if (FAILED(hr))
    {
        hr = ReaderError(hr, Detail);
        goto Done;
    }
    hr = CheckSignature(&New->Outer, Bundle);
    if (FAILED(hr))
    {
        hr = ExplainRefusal(New->Outer.File, Bundle, hr, Detail);
        goto Done;
    }
    hr = OpenInner(New, Bundle, Detail);
    if (FAILED(hr))
        goto Done;
    hr = ReadWholeFile(New->Inner.Package, APPX_FILE_MANIFEST, MANIFEST_MAX_SIZE, &New->Manifest, &New->ManifestSize);
    if (FAILED(hr))
        hr = ReaderError(hr, Detail);

Done:
    if (FAILED(hr))
        AppxSourceClose(New);
    else
        *Source = New;
    return hr;
}

VOID
AppxSourceGetInfo(
    _In_ PAPPX_SOURCE Source,
    _Out_ PAPPX_SOURCE_INFO Info)
{
    Info->Signer = Source->Inner.Signer;
    Info->Manifest = Source->Manifest;
    Info->ManifestSize = Source->ManifestSize;
    CopyMemory(Info->BlockMapHash, Source->Inner.BlockMapHash, sizeof(Info->BlockMapHash));
}

VOID
AppxSourceClose(
    _In_opt_ PAPPX_SOURCE Source)
{
    if (!Source)
        return;
    CloseSignedFile(&Source->Inner);
    CloseSignedFile(&Source->Outer);
    Free(Source->Manifest);
    Free(Source);
}

static
HRESULT
CreateParents(
    _Inout_ PWSTR Path,
    _In_ SIZE_T Root)
{
    PWSTR Separator = Path + Root;

    assert(*Separator == L'\\');
    while ((Separator = wcschr(Separator + 1, L'\\')))
    {
        *Separator = UNICODE_NULL;
        if (!CreateDirectoryW(Path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        {
            HRESULT hr = ErrorResult();

            *Separator = L'\\';
            return hr;
        }
        *Separator = L'\\';
    }
    return S_OK;
}

static
HRESULT
ExtractFile(
    _In_ PAPPX_PACKAGE Package,
    _In_ const APPX_PACKAGE_FILE *File,
    _Inout_ PWSTR Path,
    _In_ SIZE_T Root,
    _Out_writes_bytes_(COPY_SIZE) PBYTE Buffer)
{
    HANDLE Target;
    HRESULT hr;

    Path[Root] = UNICODE_NULL;
    hr = StringCchCatW(Path, APPX_PATH_SIZE, L"\\");
    if (SUCCEEDED(hr))
        hr = StringCchCatW(Path, APPX_PATH_SIZE, File->Name);
    if (FAILED(hr))
        return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
    Target = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (Target == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PATH_NOT_FOUND)
    {
        hr = CreateParents(Path, Root);
        if (FAILED(hr))
            return hr;
        Target = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    }
    if (Target == INVALID_HANDLE_VALUE)
        return ErrorResult();
    hr = CopyContents(Package, File, Target, Buffer);
    CloseHandle(Target);
    return hr;
}

HRESULT
AppxStageExtract(
    _In_ PAPPX_SOURCE Source,
    _In_ PCWSTR FullName,
    _Outptr_ PWSTR *Folder)
{
    PAPPX_PACKAGE Package = Source->Inner.Package;
    const ULONG Count = AppxPackageCountFiles(Package);
    const APPX_PACKAGE_FILE *File;
    ULONGLONG Needed = 0;
    PBYTE Buffer = NULL;
    PWSTR Path = NULL;
    SIZE_T Root;
    ULONG Index;
    HRESULT hr;

    hr = NewDeletedName(FullName, Folder);
    if (FAILED(hr))
        goto Failed;
    /* An estimate only: writing the files finds out as well that the disk is full */
    for (Index = 0; Index < Count; Index++)
        Needed += AppxPackageGetFile(Package, Index)->Size + CLUSTER_ESTIMATE;
    hr = CheckSpace(Needed);
    if (FAILED(hr))
        goto Failed;
    Buffer = Allocate(COPY_SIZE);
    Path = Allocate(APPX_PATH_SIZE * sizeof(WCHAR));
    hr = Buffer && Path ? CreateSecuredFolder(*Folder, PACKAGE_SDDL, FALSE) : E_OUTOFMEMORY;
    if (FAILED(hr))
        goto Failed;

    hr = StringCchCopyW(Path, APPX_PATH_SIZE, *Folder);
    Root = wcslen(Path);
    for (Index = 0; SUCCEEDED(hr) && Index < Count; Index++)
    {
        File = AppxPackageGetFile(Package, Index);
        if (_wcsicmp(File->Name, FILE_CONTENT_TYPES))
            hr = ExtractFile(Package, File, Path, Root, Buffer);
    }
    if (FAILED(hr))
        DeleteTree(*Folder, FALSE);

Failed:
    Free(Path);
    Free(Buffer);
    if (FAILED(hr))
    {
        Free(*Folder);
        *Folder = NULL;
    }
    return hr;
}

VOID
AppxStageDiscard(
    _In_opt_ PWSTR Folder)
{
    if (!Folder)
        return;
    if (FAILED(DeleteTree(Folder, FALSE)))
        DbgPrint("AppXSvc: %S was not deleted completely\n", Folder);
    Free(Folder);
}

/* The index is written right after this, and must not reach the disk before the files or their new place */
static
LONG
FlushVolume(
    _In_ PCWSTR Path)
{
    WCHAR Volume[] = L"\\\\.\\C:";
    LONG Error = ERROR_SUCCESS;
    HANDLE File;

    Volume[4] = *PlainPath(Path);
    File = CreateFileW(Volume, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();
    if (!FlushFileBuffers(File))
        Error = GetLastError();
    CloseHandle(File);
    return Error;
}

LONG
AppxStageCommit(
    _In_ PCWSTR Folder,
    _In_ PCWSTR FullName)
{
    WCHAR Path[MAX_PATH + APPX_BLOCK_MAP_HASH_SIZE];
    LONG Error;

    if (FAILED(AppxStageGetPath(FullName, Path, ARRAYSIZE(Path))))
        return ERROR_PATH_NOT_FOUND;
    /* A folder that no entry of the index names is a leftover */
    Error = AppxStageRemove(FullName);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (!MoveFileExW(Folder, Path, 0))
        return GetLastError();
    return FlushVolume(Path);
}

LONG
AppxStageRemove(
    _In_ PCWSTR FullName)
{
    WCHAR Path[MAX_PATH + APPX_BLOCK_MAP_HASH_SIZE];
    PWSTR Deleted;
    LONG Error;
    HRESULT hr;

    if (FAILED(AppxStageGetPath(FullName, Path, ARRAYSIZE(Path))))
        return ERROR_PATH_NOT_FOUND;
    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
    {
        Error = GetLastError();
        return Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND ? ERROR_SUCCESS : Error;
    }
    hr = NewDeletedName(FullName, &Deleted);
    if (FAILED(hr))
    {
        Free(Deleted);
        return HRESULT_FACILITY(hr) == FACILITY_WIN32 ? HRESULT_CODE(hr) : ERROR_NOT_ENOUGH_MEMORY;
    }
    if (!MoveFileExW(Path, Deleted, 0))
    {
        Error = GetLastError();
        DbgPrint("AppXSvc: the folder of %S was not removed (error %ld)\n", FullName, Error);
        Free(Deleted);
        return Error;
    }
    Error = FlushVolume(Path);
    DeleteLater(Deleted);
    Free(Deleted);
    return Error;
}

BOOL
AppxStageExists(
    _In_ PCWSTR FullName)
{
    WCHAR Path[MAX_PATH + APPX_BLOCK_MAP_HASH_SIZE];

    return SUCCEEDED(AppxStageGetPath(FullName, Path, ARRAYSIZE(Path))) && GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

VOID
AppxStageSweep(VOID)
{
    WCHAR Path[2 * MAX_PATH];
    WIN32_FIND_DATAW Data;
    SIZE_T Root;
    HANDLE Find;

    if (FAILED(AppxStageGetPath(DELETED_FOLDER, Path, MAX_PATH)))
        return;
    Root = wcslen(Path);
    StringCchCatW(Path, ARRAYSIZE(Path), L"\\*");
    Find = FindFirstFileW(Path, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
            continue;
        Path[Root + 1] = UNICODE_NULL;
        if (FAILED(StringCchCatW(Path, ARRAYSIZE(Path), Data.cFileName)))
            continue;
        DeleteLater(Path);
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
}
