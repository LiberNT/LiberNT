/*
 * PROJECT:     LiberNT Setup API
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Driver store staging for published OEM driver packages
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "setupapi_private.h"

static const WCHAR RepositoryPath[] = L"\\System32\\DriverStore\\FileRepository";
static const WCHAR VersionSection[] = L"Version";
static const WCHAR CatalogFile[] = L"CatalogFile";

static PCWSTR
GetStoreArchitecture(VOID)
{
    SYSTEM_INFO SystemInfo;

    GetNativeSystemInfo(&SystemInfo);
    switch (SystemInfo.wProcessorArchitecture)
    {
        case PROCESSOR_ARCHITECTURE_INTEL: return L"x86";
        case PROCESSOR_ARCHITECTURE_AMD64: return L"amd64";
        case PROCESSOR_ARCHITECTURE_ARM:   return L"arm";
        case PROCESSOR_ARCHITECTURE_ARM64: return L"arm64";
        case PROCESSOR_ARCHITECTURE_IA64:  return L"ia64";
        case PROCESSOR_ARCHITECTURE_LOONGARCH: return L"loongarch64";
        case PROCESSOR_ARCHITECTURE_RISCV64: return L"riscv64";
        case PROCESSOR_ARCHITECTURE_PPC:   return L"ppc";
        default:                           return L"unknown";
    }
}

static BOOL
GetRepositoryRoot(
    OUT PWSTR Buffer,
    IN DWORD BufferSize)
{
    UINT Length = GetWindowsDirectoryW(Buffer, BufferSize);

    if (Length == 0 || Length + ARRAY_SIZE(RepositoryPath) > BufferSize)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    lstrcatW(Buffer, RepositoryPath);
    return TRUE;
}

static BOOL
HashFileContents(
    IN PCWSTR FileName,
    OUT PULONGLONG Hash)
{
    BYTE Buffer[4096];
    ULONGLONG Value = 0xcbf29ce484222325ULL;
    DWORD Read, i;
    HANDLE hFile;
    BOOL Result = TRUE;

    hFile = CreateFileW(FileName, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        NULL, OPEN_EXISTING, 0, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
        return FALSE;

    for (;;)
    {
        if (!ReadFile(hFile, Buffer, sizeof(Buffer), &Read, NULL))
        {
            Result = FALSE;
            break;
        }
        if (Read == 0)
            break;

        for (i = 0; i < Read; i++)
        {
            Value ^= Buffer[i];
            Value *= 0x100000001b3ULL;
        }
    }

    CloseHandle(hFile);
    *Hash = Value;
    return Result;
}

static BOOL
FilesAreIdentical(
    IN PCWSTR FirstName,
    IN PCWSTR SecondName)
{
    BYTE First[4096], Second[4096];
    DWORD FirstRead, SecondRead;
    HANDLE hFirst, hSecond;
    BOOL Result = FALSE;

    hFirst = CreateFileW(FirstName, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, OPEN_EXISTING, 0, NULL);
    if (hFirst == INVALID_HANDLE_VALUE)
        return FALSE;

    hSecond = CreateFileW(SecondName, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          NULL, OPEN_EXISTING, 0, NULL);
    if (hSecond == INVALID_HANDLE_VALUE)
    {
        CloseHandle(hFirst);
        return FALSE;
    }

    for (;;)
    {
        if (!ReadFile(hFirst, First, sizeof(First), &FirstRead, NULL) ||
            !ReadFile(hSecond, Second, sizeof(Second), &SecondRead, NULL) ||
            FirstRead != SecondRead)
        {
            break;
        }
        if (FirstRead == 0)
        {
            Result = TRUE;
            break;
        }
        if (memcmp(First, Second, FirstRead) != 0)
            break;
    }

    CloseHandle(hSecond);
    CloseHandle(hFirst);
    return Result;
}

static BOOL
CreateDirectoryPath(
    IN PCWSTR Path)
{
    WCHAR Buffer[MAX_PATH];
    PWSTR Cursor;
    DWORD Attributes;

    if (lstrlenW(Path) >= MAX_PATH)
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return FALSE;
    }
    lstrcpyW(Buffer, Path);

    for (Cursor = Buffer + 3; ; Cursor++)
    {
        WCHAR Saved = *Cursor;

        if (Saved != L'\\' && Saved != UNICODE_NULL)
            continue;

        *Cursor = UNICODE_NULL;
        if (!CreateDirectoryW(Buffer, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
            return FALSE;
        if (Saved == UNICODE_NULL)
            break;
        *Cursor = Saved;
    }

    Attributes = GetFileAttributesW(Buffer);
    if (Attributes == INVALID_FILE_ATTRIBUTES || !(Attributes & FILE_ATTRIBUTE_DIRECTORY))
    {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return FALSE;
    }
    return TRUE;
}

static BOOL
CombinePath(
    OUT PWSTR Buffer,
    IN PCWSTR Root,
    IN PCWSTR Relative)
{
    DWORD RootLength = lstrlenW(Root);

    while (*Relative == L'\\')
        Relative++;

    if (RootLength + 1 + lstrlenW(Relative) >= MAX_PATH)
        return FALSE;

    lstrcpyW(Buffer, Root);
    if (RootLength && Buffer[RootLength - 1] != L'\\' && *Relative)
        lstrcatW(Buffer, L"\\");
    lstrcatW(Buffer, Relative);
    return TRUE;
}

static BOOL
IsSafeRelativePath(
    IN PCWSTR Relative)
{
    PCWSTR Cursor = Relative;

    if (wcschr(Relative, L':'))
        return FALSE;

    while (*Cursor)
    {
        PCWSTR End = wcschr(Cursor, L'\\');
        SIZE_T Length = End ? (SIZE_T)(End - Cursor) : wcslen(Cursor);

        if (Length == 2 && Cursor[0] == L'.' && Cursor[1] == L'.')
            return FALSE;
        if (!End)
            break;
        Cursor = End + 1;
    }
    return TRUE;
}

static BOOL
GetCompressedSourceName(
    IN PCWSTR Source,
    OUT PWSTR Compressed,
    IN DWORD CompressedSize)
{
    PWSTR Name, Extension;
    SIZE_T Length = wcslen(Source);

    if (Length + 3 > CompressedSize)
        return FALSE;

    wcscpy(Compressed, Source);
    Name = wcsrchr(Compressed, L'\\');
    Name = Name ? Name + 1 : Compressed;
    Extension = wcschr(Name, L'.');
    if (!Extension)
        wcscat(Compressed, L"._");
    else if (wcslen(Extension + 1) < 3)
        wcscat(Compressed, L"_");
    else
        Compressed[Length - 1] = L'_';

    return TRUE;
}

typedef struct _STAGE_NAME_LIST
{
    PWSTR *Names;
    DWORD Count;
    DWORD Capacity;
} STAGE_NAME_LIST, *PSTAGE_NAME_LIST;

typedef struct _STAGE_PACKAGE_CONTEXT
{
    PCWSTR SourceRoot;
    PCWSTR StoreRoot;
    STAGE_NAME_LIST Sections;
    STAGE_NAME_LIST Files;
} STAGE_PACKAGE_CONTEXT, *PSTAGE_PACKAGE_CONTEXT;

static BOOL
MarkNameSeen(
    IN OUT PSTAGE_NAME_LIST List,
    IN PCWSTR Name)
{
    PWSTR Copy;
    DWORD i;

    for (i = 0; i < List->Count; i++)
    {
        if (!_wcsicmp(List->Names[i], Name))
            return FALSE;
    }

    if (List->Count == List->Capacity)
    {
        DWORD Capacity = List->Capacity ? List->Capacity * 2 : 128;
        PWSTR *Names = List->Names ? MyRealloc(List->Names, Capacity * sizeof(PWSTR))
                                   : MyMalloc(Capacity * sizeof(PWSTR));

        if (!Names)
            return TRUE;
        List->Names = Names;
        List->Capacity = Capacity;
    }

    Copy = MyMalloc((lstrlenW(Name) + 1) * sizeof(WCHAR));
    if (!Copy)
        return TRUE;
    lstrcpyW(Copy, Name);
    List->Names[List->Count++] = Copy;
    return TRUE;
}

static VOID
FreeNameList(
    IN OUT PSTAGE_NAME_LIST List)
{
    DWORD i;

    for (i = 0; i < List->Count; i++)
        MyFree(List->Names[i]);
    MyFree(List->Names);
    List->Names = NULL;
    List->Count = List->Capacity = 0;
}

typedef struct _STAGE_CABINET_CONTEXT
{
    PCWSTR FileName;
    PCWSTR Target;
} STAGE_CABINET_CONTEXT, *PSTAGE_CABINET_CONTEXT;

static UINT CALLBACK
StageCabinetCallback(
    IN PVOID Context,
    IN UINT Notification,
    IN UINT_PTR Param1,
    IN UINT_PTR Param2)
{
    PSTAGE_CABINET_CONTEXT Stage = Context;

    switch (Notification)
    {
        case SPFILENOTIFY_FILEINCABINET:
        {
            PFILE_IN_CABINET_INFO_W Info = (PFILE_IN_CABINET_INFO_W)Param1;
            PCWSTR Name = wcsrchr(Info->NameInCabinet, L'\\');

            Name = Name ? Name + 1 : Info->NameInCabinet;
            if (_wcsicmp(Name, Stage->FileName) != 0)
                return FILEOP_SKIP;

            lstrcpynW(Info->FullTargetName, Stage->Target, ARRAY_SIZE(Info->FullTargetName));
            return FILEOP_DOIT;
        }

        case SPFILENOTIFY_FILEEXTRACTED:
            return ((PFILEPATHS_W)Param1)->Win32Error;

        case SPFILENOTIFY_NEEDNEWCABINET:
            lstrcpyW((PWSTR)Param2, ((PCABINET_INFO_W)Param1)->CabinetPath);
            return NO_ERROR;

        default:
            return NO_ERROR;
    }
}

static VOID
StagePackageFile(
    IN PCWSTR SourceRoot,
    IN PCWSTR StoreRoot,
    IN PCWSTR Relative,
    IN PCWSTR Cabinet OPTIONAL)
{
    WCHAR Source[MAX_PATH], Target[MAX_PATH], Compressed[MAX_PATH];
    STAGE_CABINET_CONTEXT Stage;
    PWSTR Last;
    DWORD Error;

    if (!IsSafeRelativePath(Relative) ||
        !CombinePath(Source, SourceRoot, Relative) ||
        !CombinePath(Target, StoreRoot, Relative))
    {
        return;
    }

    Compressed[0] = UNICODE_NULL;
    if (GetFileAttributesW(Source) == INVALID_FILE_ATTRIBUTES)
    {
        if (!GetCompressedSourceName(Source, Compressed, ARRAY_SIZE(Compressed)) ||
            GetFileAttributesW(Compressed) == INVALID_FILE_ATTRIBUTES)
        {
            Compressed[0] = UNICODE_NULL;
            if (!Cabinet || GetFileAttributesW(Cabinet) == INVALID_FILE_ATTRIBUTES)
                return;
        }
        else
        {
            Cabinet = NULL;
        }
    }
    else
    {
        Cabinet = NULL;
    }

    Last = wcsrchr(Target, L'\\');
    if (Last)
    {
        *Last = UNICODE_NULL;
        if (!CreateDirectoryPath(Target))
            return;
        *Last = L'\\';
    }

    if (Cabinet)
    {
        Stage.FileName = wcsrchr(Relative, L'\\');
        Stage.FileName = Stage.FileName ? Stage.FileName + 1 : Relative;
        Stage.Target = Target;
        if (!SetupIterateCabinetW(Cabinet, 0, StageCabinetCallback, &Stage))
            TRACE("Extracting %s from %s failed with error %lu\n", debugstr_w(Relative), debugstr_w(Cabinet), GetLastError());
    }
    else if (Compressed[0])
    {
        Error = SetupDecompressOrCopyFileW(Compressed, Target, NULL);
        if (Error != ERROR_SUCCESS)
            TRACE("Expanding %s failed with error %lu\n", debugstr_w(Compressed), Error);
    }
    else if (!CopyFileW(Source, Target, FALSE))
    {
        TRACE("Staging %s failed with error %lu\n", debugstr_w(Source), GetLastError());
    }
}

static VOID
StageCopyFile(
    IN HINF hInf,
    IN PCWSTR FileName,
    IN OUT PSTAGE_PACKAGE_CONTEXT Package)
{
    WCHAR SubDir[MAX_PATH], DiskPath[MAX_PATH], Tag[MAX_PATH], Relative[MAX_PATH], Cabinet[MAX_PATH];
    PCWSTR CabinetPath = NULL;
    SIZE_T Length;
    UINT DiskId;

    if (!MarkNameSeen(&Package->Files, FileName))
        return;

    SubDir[0] = UNICODE_NULL;
    if (!SetupGetSourceFileLocationW(hInf, NULL, FileName, &DiskId, SubDir, ARRAY_SIZE(SubDir), NULL))
        return;

    DiskPath[0] = UNICODE_NULL;
    SetupGetSourceInfoW(hInf, DiskId, SRCINFO_PATH, DiskPath, ARRAY_SIZE(DiskPath), NULL);
    Tag[0] = UNICODE_NULL;
    SetupGetSourceInfoW(hInf, DiskId, SRCINFO_TAGFILE, Tag, ARRAY_SIZE(Tag), NULL);

    if (!CombinePath(Relative, DiskPath, SubDir) ||
        lstrlenW(Relative) + 1 + lstrlenW(FileName) >= MAX_PATH)
    {
        return;
    }
    if (Relative[0] && Relative[lstrlenW(Relative) - 1] != L'\\')
        lstrcatW(Relative, L"\\");
    lstrcatW(Relative, FileName);

    Length = wcslen(Tag);
    if (Length > 4 && _wcsicmp(Tag + Length - 4, L".cab") == 0 &&
        IsSafeRelativePath(DiskPath) && IsSafeRelativePath(Tag) &&
        CombinePath(Cabinet, Package->SourceRoot, DiskPath) &&
        lstrlenW(Cabinet) + 1 + Length < MAX_PATH)
    {
        if (Cabinet[0] && Cabinet[lstrlenW(Cabinet) - 1] != L'\\')
            lstrcatW(Cabinet, L"\\");
        lstrcatW(Cabinet, Tag);
        CabinetPath = Cabinet;
    }

    StagePackageFile(Package->SourceRoot, Package->StoreRoot, Relative, CabinetPath);
}

static VOID
StageCopyFilesSection(
    IN HINF hInf,
    IN PCWSTR Section,
    IN OUT PSTAGE_PACKAGE_CONTEXT Package)
{
    WCHAR Target[MAX_PATH], Source[MAX_PATH];
    INFCONTEXT Context;

    if (Section[0] == L'@')
    {
        StageCopyFile(hInf, Section + 1, Package);
        return;
    }

    if (!MarkNameSeen(&Package->Sections, Section) ||
        !SetupFindFirstLineW(hInf, Section, NULL, &Context))
        return;

    do
    {
        if (!SetupGetStringFieldW(&Context, 1, Target, ARRAY_SIZE(Target), NULL) || !Target[0])
            continue;
        if (!SetupGetStringFieldW(&Context, 2, Source, ARRAY_SIZE(Source), NULL) || !Source[0])
            lstrcpyW(Source, Target);

        StageCopyFile(hInf, Source, Package);
    } while (SetupFindNextLine(&Context, &Context));
}

static VOID
StageCopyFiles(
    IN HINF hInf,
    IN OUT PSTAGE_PACKAGE_CONTEXT Package)
{
    WCHAR Section[MAX_INF_SECTION_NAME_LENGTH + 1], Files[MAX_INF_SECTION_NAME_LENGTH + 1];
    DWORD Index, Field, FieldCount;
    INFCONTEXT Context;
    BOOL Found;

    for (Index = 0; SetupEnumInfSectionsW(hInf, Index, Section, ARRAY_SIZE(Section), NULL); Index++)
    {
        for (Found = SetupFindFirstLineW(hInf, Section, L"CopyFiles", &Context);
             Found;
             Found = SetupFindNextMatchLineW(&Context, L"CopyFiles", &Context))
        {
            FieldCount = SetupGetFieldCount(&Context);
            for (Field = 1; Field <= FieldCount; Field++)
            {
                if (SetupGetStringFieldW(&Context, Field, Files, ARRAY_SIZE(Files), NULL) && Files[0])
                    StageCopyFilesSection(hInf, Files, Package);
            }
        }
    }
}

static VOID
StageCatalogFiles(
    IN HINF hInf,
    IN PCWSTR SourceRoot,
    IN PCWSTR StoreRoot)
{
    WCHAR Key[LINE_LEN], Value[MAX_PATH];
    INFCONTEXT Context;

    if (!SetupFindFirstLineW(hInf, VersionSection, NULL, &Context))
        return;

    do
    {
        if (!SetupGetStringFieldW(&Context, 0, Key, ARRAY_SIZE(Key), NULL) ||
            _wcsnicmp(Key, CatalogFile, ARRAY_SIZE(CatalogFile) - 1) != 0)
        {
            continue;
        }

        if (SetupGetStringFieldW(&Context, 1, Value, ARRAY_SIZE(Value), NULL) && Value[0])
            StagePackageFile(SourceRoot, StoreRoot, Value, NULL);
    } while (SetupFindNextLine(&Context, &Context));
}

/* The catalog an INF names for this platform: CatalogFile.NT<platform>, then CatalogFile.NT, then CatalogFile */
BOOL
SETUPAPI_GetInfCatalogFile(
    IN HINF hInf,
    OUT PWSTR CatalogFileName OPTIONAL,
    IN DWORD CatalogFileNameSize)
{
    WCHAR Key[LINE_LEN], Name[MAX_PATH];
    SYSTEM_INFO SystemInfo;
    INFCONTEXT Context;
    PCWSTR Platform;
    PCWSTR Suffixes[3];
    DWORD Index;

    GetNativeSystemInfo(&SystemInfo);
    switch (SystemInfo.wProcessorArchitecture)
    {
        case PROCESSOR_ARCHITECTURE_AMD64:
            Platform = L".NTamd64";
            break;
        case PROCESSOR_ARCHITECTURE_INTEL:
            Platform = L".NTx86";
            break;
        case PROCESSOR_ARCHITECTURE_ARM64:
            Platform = L".NTarm64";
            break;
        case PROCESSOR_ARCHITECTURE_ARM:
            Platform = L".NTarm";
            break;
        default:
            /* TODO: the INF decoration of a catalog for RISC-V64 is not documented; only .NT and the plain key are used */
            Platform = NULL;
            break;
    }

    Suffixes[0] = Platform;
    Suffixes[1] = L".NT";
    Suffixes[2] = L"";
    for (Index = 0; Index < ARRAY_SIZE(Suffixes); Index++)
    {
        if (Suffixes[Index] == NULL)
            continue;
        swprintf(Key, ARRAY_SIZE(Key), L"%s%s", CatalogFile, Suffixes[Index]);
        if (SetupFindFirstLineW(hInf, VersionSection, Key, &Context) &&
            SetupGetStringFieldW(&Context, 1, Name, ARRAY_SIZE(Name), NULL) && Name[0])
        {
            if (CatalogFileName && lstrlenW(Name) >= (int)CatalogFileNameSize)
                return FALSE;
            if (CatalogFileName)
                lstrcpyW(CatalogFileName, Name);
            return TRUE;
        }
    }

    return FALSE;
}

/* An INF in %windir%\INF or in the driver store is not a third-party source */
BOOL
SETUPAPI_IsSystemInfDirectory(
    IN PCWSTR Directory)
{
    WCHAR Windows[MAX_PATH], Path[MAX_PATH + 32];
    UINT Length;

    Length = GetWindowsDirectoryW(Windows, ARRAY_SIZE(Windows));
    if (Length == 0 || Length >= ARRAY_SIZE(Windows))
        return FALSE;

    swprintf(Path, ARRAY_SIZE(Path), L"%s\\INF", Windows);
    if (!lstrcmpiW(Directory, Path))
        return TRUE;
    swprintf(Path, ARRAY_SIZE(Path), L"%s\\System32\\DriverStore\\", Windows);
    return !_wcsnicmp(Directory, Path, lstrlenW(Path));
}

static BOOL
CertificateHasWhqlUsage(
    IN PCCERT_CONTEXT Certificate)
{
    CERT_ENHKEY_USAGE *Usage;
    DWORD Size = 0, Index;
    BOOL Found = FALSE;

    if (!CertGetEnhancedKeyUsage(Certificate, 0, NULL, &Size) || Size == 0)
        return FALSE;
    Usage = MyMalloc(Size);
    if (!Usage)
        return FALSE;
    if (CertGetEnhancedKeyUsage(Certificate, 0, Usage, &Size))
    {
        for (Index = 0; Index < Usage->cUsageIdentifier && !Found; Index++)
            Found = !strcmp(Usage->rgpszUsageIdentifier[Index], szOID_WHQL_CRYPTO);
    }
    MyFree(Usage);
    return Found;
}

/* The signer score Windows 11 records for a third-party package: 0x0D000004 for a catalog a Microsoft hardware publisher signed */
DWORD
SETUPAPI_GetCatalogSignerScore(
    IN PCWSTR CatalogPath)
{
    GUID Action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_FILE_INFO File;
    WINTRUST_DATA Data;
    CRYPT_PROVIDER_DATA *Provider;
    CRYPT_PROVIDER_SGNR *Signer;
    CERT_CHAIN_POLICY_PARA Policy;
    CERT_CHAIN_POLICY_STATUS Result;
    DWORD Score = SIGNERSCORE_UNSIGNED;

    ZeroMemory(&File, sizeof(File));
    File.cbStruct = sizeof(File);
    File.pcwszFilePath = CatalogPath;
    ZeroMemory(&Data, sizeof(Data));
    Data.cbStruct = sizeof(Data);
    Data.dwUIChoice = WTD_UI_NONE;
    Data.fdwRevocationChecks = WTD_REVOKE_NONE;
    Data.dwUnionChoice = WTD_CHOICE_FILE;
    Data.pFile = &File;
    Data.dwStateAction = WTD_STATEACTION_VERIFY;
    Data.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL | WTD_REVOCATION_CHECK_NONE;

    /* FIXME: Windows 11 refuses a package whose catalog does not verify; such a package is staged as unsigned */
    if (WinVerifyTrust((HWND)INVALID_HANDLE_VALUE, &Action, &Data) == ERROR_SUCCESS)
    {
        Provider = WTHelperProvDataFromStateData(Data.hWVTStateData);
        Signer = Provider ? WTHelperGetProvSignerFromChain(Provider, 0, FALSE, 0) : NULL;
        ZeroMemory(&Policy, sizeof(Policy));
        Policy.cbSize = sizeof(Policy);
        ZeroMemory(&Result, sizeof(Result));
        Result.cbSize = sizeof(Result);
        if (Signer && Signer->pChainContext && Signer->pChainContext->cChain &&
            Signer->pChainContext->rgpChain[0]->cElement &&
            CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_MICROSOFT_ROOT, Signer->pChainContext, &Policy, &Result) &&
            Result.dwError == ERROR_SUCCESS &&
            CertificateHasWhqlUsage(Signer->pChainContext->rgpChain[0]->rgpElement[0]->pCertContext))
        {
            Score = SIGNERSCORE_UNCLASSIFIED;
        }
        else
        {
            /* TODO: the score Windows 11 records for a catalog signed outside the Microsoft hardware program is not measured */
            Score = SIGNERSCORE_AUTHENTICODE;
        }
    }

    Data.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust((HWND)INVALID_HANDLE_VALUE, &Action, &Data);
    return Score;
}

BOOL
SETUPAPI_GetDriverPackageId(
    IN PCWSTR InfFileName,
    IN PCWSTR InfBaseName,
    OUT PWSTR PackageId,
    IN DWORD PackageIdSize)
{
    ULONGLONG Hash;

    if (!HashFileContents(InfFileName, &Hash))
        return FALSE;

    if ((DWORD)lstrlenW(InfBaseName) + 32 >= PackageIdSize)
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return FALSE;
    }

    swprintf(PackageId, PackageIdSize, L"%s_%s_%016I64x", InfBaseName, GetStoreArchitecture(), Hash);
    CharLowerW(PackageId);
    return TRUE;
}

static BOOL
BuildStoreDirectory(
    IN PCWSTR InfFileName,
    IN PCWSTR InfBaseName,
    OUT PWSTR StoreDirectory)
{
    WCHAR Root[MAX_PATH], Name[MAX_PATH];

    if (!GetRepositoryRoot(Root, ARRAY_SIZE(Root)) ||
        !SETUPAPI_GetDriverPackageId(InfFileName, InfBaseName, Name, ARRAY_SIZE(Name)))
    {
        return FALSE;
    }

    if (!CombinePath(StoreDirectory, Root, Name))
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return FALSE;
    }
    return TRUE;
}

static BOOL
IsSystemInfDirectory(
    IN PCWSTR Directory)
{
    WCHAR InfDirectory[MAX_PATH];
    SIZE_T Length;
    UINT Result;

    Result = GetSystemWindowsDirectoryW(InfDirectory, ARRAY_SIZE(InfDirectory));
    if (Result == 0 || Result + 5 >= ARRAY_SIZE(InfDirectory))
        return FALSE;
    lstrcatW(InfDirectory, L"\\inf");

    Length = lstrlenW(InfDirectory);
    return _wcsnicmp(Directory, InfDirectory, Length) == 0 &&
           (Directory[Length] == UNICODE_NULL ||
            (Directory[Length] == L'\\' && Directory[Length + 1] == UNICODE_NULL));
}

BOOL
SETUPAPI_StageDriverPackage(
    IN PCWSTR SourceInfFileName)
{
    WCHAR Source[MAX_PATH], SourceRoot[MAX_PATH], Root[MAX_PATH], Store[MAX_PATH], Target[MAX_PATH];
    STAGE_PACKAGE_CONTEXT Package;
    PWSTR BaseName;
    HINF hInf;
    DWORD Length;

    Length = GetFullPathNameW(SourceInfFileName, ARRAY_SIZE(Source), Source, &BaseName);
    if (Length == 0 || Length >= ARRAY_SIZE(Source) || !BaseName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    lstrcpynW(SourceRoot, Source, (INT)(BaseName - Source) + 1);

    if (!GetRepositoryRoot(Root, ARRAY_SIZE(Root)))
        return FALSE;
    if (_wcsnicmp(SourceRoot, Root, lstrlenW(Root)) == 0 || IsSystemInfDirectory(SourceRoot))
        return TRUE;

    if (!BuildStoreDirectory(Source, BaseName, Store) ||
        !CombinePath(Target, Store, BaseName))
    {
        return FALSE;
    }

    if (GetFileAttributesW(Target) != INVALID_FILE_ATTRIBUTES && FilesAreIdentical(Source, Target))
        return TRUE;

    if (!CreateDirectoryPath(Store))
        return FALSE;

    hInf = SetupOpenInfFileW(Source, NULL, INF_STYLE_WIN4, NULL);
    if (hInf != INVALID_HANDLE_VALUE)
    {
        StageCatalogFiles(hInf, SourceRoot, Store);

        ZeroMemory(&Package, sizeof(Package));
        Package.SourceRoot = SourceRoot;
        Package.StoreRoot = Store;
        StageCopyFiles(hInf, &Package);
        FreeNameList(&Package.Sections);
        FreeNameList(&Package.Files);

        SetupCloseInfFile(hInf);
    }

    return CopyFileW(Source, Target, FALSE);
}

static BOOL
GetPublishedInfPath(
    IN PCWSTR FileName,
    OUT PWSTR Buffer)
{
    UINT Length;

    if (wcschr(FileName, L'\\') || wcschr(FileName, L'/'))
    {
        Length = GetFullPathNameW(FileName, MAX_PATH, Buffer, NULL);
        return Length != 0 && Length < MAX_PATH;
    }

    Length = GetSystemWindowsDirectoryW(Buffer, MAX_PATH);
    if (Length == 0 || Length + 5 + lstrlenW(FileName) >= MAX_PATH)
        return FALSE;

    lstrcatW(Buffer, L"\\inf\\");
    lstrcatW(Buffer, FileName);
    return TRUE;
}

static BOOL
FindStoreInf(
    IN PCWSTR Published,
    IN PCWSTR RequiredName,
    OUT PWSTR StoreInfFileName)
{
    WCHAR Root[MAX_PATH], Pattern[MAX_PATH], Candidate[MAX_PATH], Suffix[64];
    WIN32_FIND_DATAW FindData;
    ULONGLONG Hash;
    HANDLE hFind;
    BOOL Found = FALSE;

    if (!GetRepositoryRoot(Root, ARRAY_SIZE(Root)))
        return FALSE;

    if (_wcsnicmp(Published, Root, lstrlenW(Root)) == 0)
    {
        if (GetFileAttributesW(Published) == INVALID_FILE_ATTRIBUTES)
            return FALSE;
        lstrcpyW(StoreInfFileName, Published);
        return TRUE;
    }

    if (!HashFileContents(Published, &Hash))
        return FALSE;

    swprintf(Suffix, ARRAY_SIZE(Suffix), L"_%s_%016I64x", GetStoreArchitecture(), Hash);
    if (lstrlenW(Root) + 2 + lstrlenW(Suffix) >= MAX_PATH)
        return FALSE;

    lstrcpyW(Pattern, Root);
    lstrcatW(Pattern, L"\\*");
    lstrcatW(Pattern, Suffix);

    hFind = FindFirstFileW(Pattern, &FindData);
    if (hFind == INVALID_HANDLE_VALUE)
        return FALSE;

    do
    {
        WCHAR InfName[MAX_PATH];
        DWORD NameLength = lstrlenW(FindData.cFileName);
        DWORD SuffixLength = lstrlenW(Suffix);

        if (!(FindData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || NameLength <= SuffixLength)
            continue;

        lstrcpynW(InfName, FindData.cFileName, NameLength - SuffixLength + 1);
        if (RequiredName && _wcsicmp(InfName, RequiredName))
            continue;
        if (lstrlenW(Root) + 2 + NameLength + lstrlenW(InfName) >= MAX_PATH)
            continue;

        swprintf(Candidate, ARRAY_SIZE(Candidate), L"%s\\%s\\%s", Root, FindData.cFileName, InfName);
        if (FilesAreIdentical(Published, Candidate))
        {
            lstrcpyW(StoreInfFileName, Candidate);
            Found = TRUE;
        }
    } while (!Found && FindNextFileW(hFind, &FindData));

    FindClose(hFind);
    return Found;
}

BOOL
SETUPAPI_FindDriverStoreInf(
    IN PCWSTR FileName,
    OUT PWSTR StoreInfFileName)
{
    WCHAR Published[MAX_PATH];

    if (!GetPublishedInfPath(FileName, Published))
        return FALSE;
    return FindStoreInf(Published, NULL, StoreInfFileName);
}

PCWSTR
SETUPAPI_GetInfSourceDirectory(
    IN const struct InfFileDetails *InfFileDetails,
    OUT PWSTR Buffer)
{
    WCHAR Published[MAX_PATH];
    PWSTR Last;

    if (!InfFileDetails->DirectoryName ||
        _wcsnicmp(InfFileDetails->FileName, L"oem", 3) != 0 ||
        !IsSystemInfDirectory(InfFileDetails->DirectoryName) ||
        !CombinePath(Published, InfFileDetails->DirectoryName, InfFileDetails->FileName) ||
        !SETUPAPI_FindDriverStoreInf(Published, Buffer))
    {
        return InfFileDetails->DirectoryName;
    }

    Last = wcsrchr(Buffer, L'\\');
    if (!Last)
        return InfFileDetails->DirectoryName;

    *Last = UNICODE_NULL;
    return Buffer;
}

VOID
SETUPAPI_RecordPublishedDriverPackage(
    IN PCWSTR PublishedInfFileName,
    IN PCWSTR SourceInfFileName)
{
    WCHAR Source[MAX_PATH];
    PCWSTR PublishedName;
    PWSTR BaseName;
    DWORD Length;

    PublishedName = wcsrchr(PublishedInfFileName, L'\\');
    PublishedName = PublishedName ? PublishedName + 1 : PublishedInfFileName;

    Length = GetFullPathNameW(SourceInfFileName, ARRAY_SIZE(Source), Source, &BaseName);
    if (Length == 0 || Length >= ARRAY_SIZE(Source) || !BaseName || BaseName == Source)
        return;

    BaseName[-1] = UNICODE_NULL;
    SETUPAPI_RecordDriverDatabasePackage(PublishedInfFileName, PublishedName, BaseName, Source);
}

BOOL
SETUPAPI_IsDriverPackageRecorded(
    IN PCWSTR PublishedInfFileName,
    IN PCWSTR SourceInfFileName)
{
    WCHAR Path[2 * MAX_PATH], PackageId[MAX_PATH], Active[MAX_PATH];
    PCWSTR PublishedName, InfName;
    DWORD Size = sizeof(Active);
    HKEY Package;

    PublishedName = wcsrchr(PublishedInfFileName, L'\\');
    PublishedName = PublishedName ? PublishedName + 1 : PublishedInfFileName;
    InfName = wcsrchr(SourceInfFileName, L'\\');
    InfName = InfName ? InfName + 1 : SourceInfFileName;

    if (!SETUPAPI_GetDriverPackageId(PublishedInfFileName, InfName, PackageId, ARRAY_SIZE(PackageId)))
        return FALSE;

    swprintf(Path, ARRAY_SIZE(Path), L"SYSTEM\\DriverDatabase\\DriverInfFiles\\%s", PublishedName);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, Path, L"Active", RRF_RT_REG_SZ, NULL, Active, &Size) != ERROR_SUCCESS ||
        lstrcmpiW(Active, PackageId) != 0)
    {
        return FALSE;
    }

    swprintf(Path, ARRAY_SIZE(Path), L"SYSTEM\\DriverDatabase\\DriverPackages\\%s", PackageId);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE, &Package) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(Package);
    return TRUE;
}

BOOL
SETUPAPI_GetOriginalInfName(
    IN PCWSTR PublishedInfFileName,
    OUT PWSTR OriginalName,
    IN DWORD OriginalNameSize)
{
    WCHAR Directory[MAX_PATH], StoreInf[MAX_PATH];
    WIN32_FIND_DATAW FindData;
    HANDLE hFind;
    PWSTR Last;

    if (lstrlenW(PublishedInfFileName) >= ARRAY_SIZE(Directory))
        return FALSE;
    lstrcpyW(Directory, PublishedInfFileName);
    Last = wcsrchr(Directory, L'\\');
    if (!Last)
        return FALSE;
    *Last = UNICODE_NULL;
    if (!IsSystemInfDirectory(Directory) ||
        !FindStoreInf(PublishedInfFileName, NULL, StoreInf))
    {
        return FALSE;
    }

    hFind = FindFirstFileW(StoreInf, &FindData);
    if (hFind == INVALID_HANDLE_VALUE)
        return FALSE;
    FindClose(hFind);

    if ((DWORD)lstrlenW(FindData.cFileName) >= OriginalNameSize)
        return FALSE;
    lstrcpyW(OriginalName, FindData.cFileName);
    return TRUE;
}

VOID
SETUPAPI_RecordInstalledDriverPackage(
    IN const struct InfFileDetails *InfFileDetails)
{
    WCHAR Published[MAX_PATH], Path[MAX_PATH + 64];
    HKEY Key;

    if (!InfFileDetails->DirectoryName ||
        _wcsnicmp(InfFileDetails->FileName, L"oem", 3) == 0 ||
        !IsSystemInfDirectory(InfFileDetails->DirectoryName) ||
        !CombinePath(Published, InfFileDetails->DirectoryName, InfFileDetails->FileName))
    {
        return;
    }

    swprintf(Path, ARRAY_SIZE(Path), L"SYSTEM\\DriverDatabase\\DriverInfFiles\\%s", InfFileDetails->FileName);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE, &Key) == ERROR_SUCCESS)
    {
        RegCloseKey(Key);
        return;
    }

    SETUPAPI_RecordDriverDatabasePackage(Published, InfFileDetails->FileName, InfFileDetails->FileName, NULL);
}

static BOOL
DeleteDirectoryTree(
    IN PCWSTR Directory)
{
    WCHAR Path[MAX_PATH];
    WIN32_FIND_DATAW FindData;
    HANDLE hFind;

    if (!CombinePath(Path, Directory, L"*"))
        return FALSE;

    hFind = FindFirstFileW(Path, &FindData);
    if (hFind != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!wcscmp(FindData.cFileName, L".") || !wcscmp(FindData.cFileName, L".."))
                continue;
            if (!CombinePath(Path, Directory, FindData.cFileName))
                continue;

            if (FindData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            {
                DeleteDirectoryTree(Path);
            }
            else
            {
                SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(Path);
            }
        } while (FindNextFileW(hFind, &FindData));
        FindClose(hFind);
    }

    return RemoveDirectoryW(Directory);
}

BOOL
SETUPAPI_DeleteDriverStorePackage(
    IN PCWSTR PublishedInfFileName)
{
    WCHAR StoreInf[MAX_PATH];
    PWSTR Last;

    if (!SETUPAPI_FindDriverStoreInf(PublishedInfFileName, StoreInf))
        return TRUE;

    Last = wcsrchr(StoreInf, L'\\');
    if (!Last)
        return TRUE;

    *Last = UNICODE_NULL;
    return DeleteDirectoryTree(StoreInf);
}

static HRESULT
CheckStoreRequest(
    IN WORD Architecture,
    IN PDWORD ReturnLength)
{
    SYSTEM_INFO SystemInfo;

    if (*ReturnLength < MAX_PATH)
        return E_INVALIDARG;

    GetSystemInfo(&SystemInfo);
    if (Architecture != SystemInfo.wProcessorArchitecture)
        return E_INVALIDARG;

    return S_OK;
}

static HRESULT
ReturnStorePath(
    IN PCWSTR Path,
    OUT PWSTR ReturnPath,
    IN OUT PDWORD ReturnLength)
{
    DWORD Length = lstrlenW(Path) + 1;

    if (Length > *ReturnLength)
    {
        *ReturnLength = Length;
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }

    lstrcpyW(ReturnPath, Path);
    *ReturnLength = Length;
    return S_OK;
}

static BOOL
FindSourceStoreInf(
    IN PCWSTR InfPath,
    OUT PWSTR Source,
    OUT PWSTR StoreInfFileName)
{
    PWSTR BaseName;
    DWORD Length;

    Length = GetFullPathNameW(InfPath, MAX_PATH, Source, &BaseName);
    if (Length == 0 || Length >= MAX_PATH || !BaseName)
        return FALSE;

    return FindStoreInf(Source, BaseName, StoreInfFileName);
}

static VOID
DeletePublishedInfs(
    IN PCWSTR StoreInfFileName)
{
    WCHAR InfDirectory[MAX_PATH], Pattern[MAX_PATH], Published[MAX_PATH];
    WIN32_FIND_DATAW FindData;
    HANDLE hFind;
    PWSTR Extension;
    UINT Length;

    Length = GetSystemWindowsDirectoryW(InfDirectory, ARRAY_SIZE(InfDirectory));
    if (Length == 0 || Length + 5 >= ARRAY_SIZE(InfDirectory))
        return;
    lstrcatW(InfDirectory, L"\\inf");

    if (!CombinePath(Pattern, InfDirectory, L"oem*.inf"))
        return;

    hFind = FindFirstFileW(Pattern, &FindData);
    if (hFind == INVALID_HANDLE_VALUE)
        return;

    do
    {
        if ((FindData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            !CombinePath(Published, InfDirectory, FindData.cFileName) ||
            !FilesAreIdentical(Published, StoreInfFileName))
        {
            continue;
        }

        DeleteFileW(Published);
        Extension = wcsrchr(Published, L'.');
        if (Extension)
        {
            lstrcpyW(Extension, L".pnf");
            DeleteFileW(Published);
        }
    } while (FindNextFileW(hFind, &FindData));

    FindClose(hFind);
}

HRESULT
WINAPI
DriverStoreFindDriverPackageW(
    IN PCWSTR InfPath,
    IN PVOID Reserved1,
    IN PVOID Reserved2,
    IN WORD Architecture,
    IN PVOID Reserved3,
    OUT PWSTR ReturnPath,
    IN OUT PDWORD ReturnLength)
{
    WCHAR Source[MAX_PATH], StoreInf[MAX_PATH];
    HRESULT hr;

    hr = CheckStoreRequest(Architecture, ReturnLength);
    if (FAILED(hr))
        return hr;

    Source[0] = UNICODE_NULL;
    if (FindSourceStoreInf(InfPath, Source, StoreInf))
        return ReturnStorePath(StoreInf, ReturnPath, ReturnLength);

    *ReturnPath = UNICODE_NULL;
    *ReturnLength = 0;
    if (GetFileAttributesW(Source) == INVALID_FILE_ATTRIBUTES)
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
}

HRESULT
WINAPI
DriverStoreAddDriverPackageW(
    IN PCWSTR InfPath,
    IN PVOID Reserved1,
    IN PVOID Reserved2,
    IN WORD Architecture,
    OUT PWSTR ReturnPath,
    IN OUT PDWORD ReturnLength)
{
    WCHAR Source[MAX_PATH], StoreInf[MAX_PATH];
    HRESULT hr;

    hr = CheckStoreRequest(Architecture, ReturnLength);
    if (FAILED(hr))
        return hr;

    if (!FindSourceStoreInf(InfPath, Source, StoreInf))
    {
        if (GetFileAttributesW(Source) == INVALID_FILE_ATTRIBUTES)
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        if (!SetupCopyOEMInfW(Source, NULL, SPOST_NONE, 0, NULL, 0, NULL, NULL))
            return HRESULT_FROM_WIN32(GetLastError());
        if (!FindSourceStoreInf(Source, Source, StoreInf))
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    }

    return ReturnStorePath(StoreInf, ReturnPath, ReturnLength);
}

HRESULT
WINAPI
DriverStoreDeleteDriverPackageW(
    IN PCWSTR InfPath,
    IN PVOID Reserved1,
    IN PVOID Reserved2)
{
    WCHAR Source[MAX_PATH], StoreInf[MAX_PATH];
    PWSTR Last;

    if (!FindSourceStoreInf(InfPath, Source, StoreInf))
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);

    DeletePublishedInfs(StoreInf);

    Last = wcsrchr(StoreInf, L'\\');
    if (!Last)
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);

    *Last = UNICODE_NULL;
    if (!DeleteDirectoryTree(StoreInf))
        return HRESULT_FROM_WIN32(GetLastError());

    return S_OK;
}

static PWSTR
StoreAnsiToUnicode(
    IN PCSTR String)
{
    PWSTR Result;
    INT Length;

    Length = MultiByteToWideChar(CP_ACP, 0, String, -1, NULL, 0);
    if (Length == 0)
        return NULL;

    Result = MyMalloc(Length * sizeof(WCHAR));
    if (Result)
        MultiByteToWideChar(CP_ACP, 0, String, -1, Result, Length);
    return Result;
}

static HRESULT
ReturnStorePathA(
    IN HRESULT hr,
    IN PCWSTR PathW,
    OUT PSTR ReturnPath,
    IN OUT PDWORD ReturnLength)
{
    INT Length;

    if (FAILED(hr))
    {
        if (hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND) ||
            hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND))
        {
            *ReturnPath = ANSI_NULL;
            *ReturnLength = 0;
        }
        return hr;
    }

    Length = WideCharToMultiByte(CP_ACP, 0, PathW, -1, NULL, 0, NULL, NULL);
    if ((DWORD)Length > *ReturnLength)
    {
        *ReturnLength = Length;
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }

    WideCharToMultiByte(CP_ACP, 0, PathW, -1, ReturnPath, Length, NULL, NULL);
    *ReturnLength = Length;
    return S_OK;
}

HRESULT
WINAPI
DriverStoreFindDriverPackageA(
    IN PCSTR InfPath,
    IN PVOID Reserved1,
    IN PVOID Reserved2,
    IN WORD Architecture,
    IN PVOID Reserved3,
    OUT PSTR ReturnPath,
    IN OUT PDWORD ReturnLength)
{
    WCHAR PathW[MAX_PATH];
    DWORD LengthW = ARRAY_SIZE(PathW);
    PWSTR InfPathW;
    HRESULT hr;

    if (*ReturnLength < MAX_PATH)
        return E_INVALIDARG;

    InfPathW = StoreAnsiToUnicode(InfPath);
    if (!InfPathW)
        return E_OUTOFMEMORY;

    hr = DriverStoreFindDriverPackageW(InfPathW, Reserved1, Reserved2, Architecture, Reserved3, PathW, &LengthW);
    MyFree(InfPathW);
    return ReturnStorePathA(hr, PathW, ReturnPath, ReturnLength);
}

HRESULT
WINAPI
DriverStoreAddDriverPackageA(
    IN PCSTR InfPath,
    IN PVOID Reserved1,
    IN PVOID Reserved2,
    IN WORD Architecture,
    OUT PSTR ReturnPath,
    IN OUT PDWORD ReturnLength)
{
    WCHAR PathW[MAX_PATH];
    DWORD LengthW = ARRAY_SIZE(PathW);
    PWSTR InfPathW;
    HRESULT hr;

    if (*ReturnLength < MAX_PATH)
        return E_INVALIDARG;

    InfPathW = StoreAnsiToUnicode(InfPath);
    if (!InfPathW)
        return E_OUTOFMEMORY;

    hr = DriverStoreAddDriverPackageW(InfPathW, Reserved1, Reserved2, Architecture, PathW, &LengthW);
    MyFree(InfPathW);
    return ReturnStorePathA(hr, PathW, ReturnPath, ReturnLength);
}

HRESULT
WINAPI
DriverStoreDeleteDriverPackageA(
    IN PCSTR InfPath,
    IN PVOID Reserved1,
    IN PVOID Reserved2)
{
    PWSTR InfPathW;
    HRESULT hr;

    InfPathW = StoreAnsiToUnicode(InfPath);
    if (!InfPathW)
        return E_OUTOFMEMORY;

    hr = DriverStoreDeleteDriverPackageW(InfPathW, Reserved1, Reserved2);
    MyFree(InfPathW);
    return hr;
}

static BOOL
ReturnPublishedName(
    IN PCWSTR Path,
    OUT PWSTR ReturnBuffer,
    IN DWORD ReturnBufferSize,
    OUT PDWORD RequiredSize)
{
    PCWSTR Name = wcsrchr(Path, L'\\');
    DWORD Length;

    Name = Name ? Name + 1 : Path;
    Length = lstrlenW(Name) + 1;
    if (RequiredSize)
        *RequiredSize = Length;
    if (!ReturnBuffer)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (ReturnBufferSize < Length)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    lstrcpyW(ReturnBuffer, Name);
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

BOOL
WINAPI
SetupGetInfPublishedNameW(
    IN PCWSTR DriverStoreLocation,
    OUT PWSTR ReturnBuffer,
    IN DWORD ReturnBufferSize,
    OUT PDWORD RequiredSize)
{
    WCHAR Full[MAX_PATH], InfDir[MAX_PATH], Pattern[MAX_PATH], Candidate[MAX_PATH], Root[MAX_PATH];
    WIN32_FIND_DATAW FindData;
    HANDLE hFind;
    DWORD Length;

    if (!DriverStoreLocation || (!ReturnBuffer && ReturnBufferSize))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Length = GetFullPathNameW(DriverStoreLocation, ARRAY_SIZE(Full), Full, NULL);
    if (!Length || Length >= ARRAY_SIZE(Full))
    {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }
    if (GetFileAttributesW(Full) == INVALID_FILE_ATTRIBUTES)
        return FALSE;

    Length = GetSystemWindowsDirectoryW(InfDir, ARRAY_SIZE(InfDir));
    if (!Length || Length + 6 >= ARRAY_SIZE(InfDir))
        return FALSE;
    lstrcatW(InfDir, L"\\inf\\");

    if (!_wcsnicmp(Full, InfDir, lstrlenW(InfDir)) && !wcschr(Full + lstrlenW(InfDir), L'\\'))
        return ReturnPublishedName(Full, ReturnBuffer, ReturnBufferSize, RequiredSize);

    if (!GetRepositoryRoot(Root, ARRAY_SIZE(Root)) || _wcsnicmp(Full, Root, lstrlenW(Root)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    lstrcpyW(Pattern, InfDir);
    lstrcatW(Pattern, L"oem*.inf");
    hFind = FindFirstFileW(Pattern, &FindData);
    if (hFind != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (lstrlenW(InfDir) + lstrlenW(FindData.cFileName) >= ARRAY_SIZE(Candidate))
                continue;
            lstrcpyW(Candidate, InfDir);
            lstrcatW(Candidate, FindData.cFileName);
            if (FilesAreIdentical(Candidate, Full))
            {
                FindClose(hFind);
                return ReturnPublishedName(Candidate, ReturnBuffer, ReturnBufferSize, RequiredSize);
            }
        } while (FindNextFileW(hFind, &FindData));
        FindClose(hFind);
    }

    SetLastError(ERROR_FILE_NOT_FOUND);
    return FALSE;
}

static BOOL
ReturnAnsiPath(
    IN PCWSTR Wide,
    OUT PSTR ReturnBuffer,
    IN DWORD ReturnBufferSize,
    OUT PDWORD RequiredSize)
{
    int Length = WideCharToMultiByte(CP_ACP, 0, Wide, -1, NULL, 0, NULL, NULL);

    if (RequiredSize)
        *RequiredSize = Length;
    if (!ReturnBuffer || ReturnBufferSize < (DWORD)Length)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    WideCharToMultiByte(CP_ACP, 0, Wide, -1, ReturnBuffer, Length, NULL, NULL);
    return TRUE;
}

BOOL
WINAPI
SetupGetInfPublishedNameA(
    IN PCSTR DriverStoreLocation,
    OUT PSTR ReturnBuffer,
    IN DWORD ReturnBufferSize,
    OUT PDWORD RequiredSize)
{
    WCHAR Location[MAX_PATH], Result[MAX_PATH];

    if (!DriverStoreLocation || (!ReturnBuffer && ReturnBufferSize))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!MultiByteToWideChar(CP_ACP, 0, DriverStoreLocation, -1, Location, ARRAY_SIZE(Location)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!SetupGetInfPublishedNameW(Location, Result, ARRAY_SIZE(Result), NULL))
        return FALSE;
    return ReturnAnsiPath(Result, ReturnBuffer, ReturnBufferSize, RequiredSize);
}

BOOL
WINAPI
SetupGetInfDriverStoreLocationA(
    IN PCSTR FileName,
    IN PSP_ALTPLATFORM_INFO AlternativePlatformInfo,
    IN PCSTR LocaleName,
    OUT PSTR ReturnBuffer,
    IN DWORD ReturnBufferSize,
    OUT PDWORD RequiredSize)
{
    WCHAR File[MAX_PATH], Locale[LOCALE_NAME_MAX_LENGTH], Result[MAX_PATH];

    if (!FileName || (!ReturnBuffer && ReturnBufferSize))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!MultiByteToWideChar(CP_ACP, 0, FileName, -1, File, ARRAY_SIZE(File)) ||
        (LocaleName && !MultiByteToWideChar(CP_ACP, 0, LocaleName, -1, Locale, ARRAY_SIZE(Locale))))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!SetupGetInfDriverStoreLocationW(File, AlternativePlatformInfo, LocaleName ? Locale : NULL,
                                         Result, ARRAY_SIZE(Result), NULL))
        return FALSE;
    return ReturnAnsiPath(Result, ReturnBuffer, ReturnBufferSize, RequiredSize);
}
