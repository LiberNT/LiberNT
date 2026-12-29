/*
 * PROJECT:     LiberNT AppX Deployment Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registers and removes packages for the calling user
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxsvc.h"
#include <psapi.h>
#include <stdarg.h>
#include <appmodel.h>
#include <bcrypt.h>
#include <initguid.h>
#include <knownfolders.h>
#include <shlobj.h>
#include <shlwapi.h>
#define NTOS_MODE_USER
#include <ndk/mmtypes.h>
#include <ndk/psfuncs.h>
#include <ndk/rtlfuncs.h>

HRESULT WINAPI IsDeveloperModeEnabled(_Out_ BOOL *Enabled);

/* DeploymentOptions and RemovalOptions of Windows.Management.Deployment */
#define OPTION_FORCE_SHUTDOWN 0x1
#define OPTION_DEVELOPMENT_MODE 0x2
#define OPTION_ALL_RESOURCES 0x20
#define OPTION_FORCE_TARGET_SHUTDOWN 0x40
#define OPTION_PRESERVE_DATA 0x1000
#define REGISTER_OPTIONS \
    (OPTION_FORCE_SHUTDOWN | OPTION_DEVELOPMENT_MODE | OPTION_ALL_RESOURCES | OPTION_FORCE_TARGET_SHUTDOWN)
#define ADD_OPTIONS (OPTION_FORCE_SHUTDOWN | OPTION_ALL_RESOURCES | OPTION_FORCE_TARGET_SHUTDOWN)

/* The publisher attribute that marks an unsigned package, from "Create an unsigned MSIX package" on Microsoft Learn */
#define UNSIGNED_PUBLISHER L"OID.2.25.311729368913984317654407730594956997722=1"

/* What the user can make slow, so that it is done while the lock is not held */
typedef enum _DEPLOYMENT_NEED
{
    NeedFiles,
    NeedClosed,
    NeedData,
    NeedFolderName
} DEPLOYMENT_NEED;

typedef struct _DEPLOYMENT
{
    HANDLE Token;
    WCHAR Sid[APPX_INDEX_NAME_SIZE];
    WCHAR FullName[APPX_FULL_NAME_SIZE];
    WCHAR Family[APPX_FAMILY_NAME_SIZE];
    APPX_MANIFEST Manifest;
    BYTE Hash[APPX_HASH_SIZE];
    WCHAR Folder[APPX_PATH_SIZE];
    WCHAR RealFolder[APPX_PATH_SIZE];
    /* NULL for an unpacked package */
    PAPPX_SOURCE Source;
    APPX_SOURCE_INFO Info;
    PWSTR StagedFolder;
    DEPLOYMENT_NEED Need;
    /* The folder that the same unpacked package is registered from, and whether it is this one */
    WCHAR OldFolder[APPX_PATH_SIZE];
    BOOL FolderCompared;
    BOOL SameFolder;
    /* The applications of this package are to be closed */
    WCHAR OldName[APPX_INDEX_NAME_SIZE];
    ULONG Closings;
    /* The user has an older package, which keeps its data when it cannot be updated */
    BOOL Update;
    BOOL DataReady;
    BOOL DataCreated;
    BOOL Registered;
    BOOL Added;
} DEPLOYMENT, *PDEPLOYMENT;

/*
 * Holds up all users, so what a user can make wait is done without it: they can leave a break of their oplock unanswered.
 * FIXME: a folder of a package is renamed with it, which another file system may keep waiting for the files in it
 */
SRWLOCK AppxDeploymentLock = SRWLOCK_INIT;

/* The users who have a deployment running, one for each */
typedef struct _DEPLOYING_USER
{
    LIST_ENTRY Entry;
    PCWSTR Sid;
} DEPLOYING_USER, *PDEPLOYING_USER;

static SRWLOCK DeployingLock = SRWLOCK_INIT;
static CONDITION_VARIABLE DeployingChanged = CONDITION_VARIABLE_INIT;
static LIST_ENTRY DeployingUsers = { &DeployingUsers, &DeployingUsers };

#define END_TIMEOUT 5000
#define END_TRIES 3

static
HRESULT
Fail(
    _In_ HRESULT Code,
    _In_ HRESULT DetailCode,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text,
    _In_ PCWSTR Format,
    ...)
{
    const SIZE_T Size = 1024;
    va_list Arguments;

    assert(FAILED(Code));
    assert(FAILED(DetailCode));
    assert(*Text == NULL);
    *Detail = DetailCode;
    *Text = HeapAlloc(GetProcessHeap(), 0, Size * sizeof(WCHAR));
    if (*Text)
    {
        va_start(Arguments, Format);
        StringCchVPrintfW(*Text, Size, Format, Arguments);
        va_end(Arguments);
    }
    return Code;
}

#define FAIL(Error, DetailCode, ...) Fail(HRESULT_FROM_WIN32(Error), DetailCode, Detail, Text, __VA_ARGS__)
#define FAIL_SAME(Error, ...) FAIL(Error, HRESULT_FROM_WIN32(Error), __VA_ARGS__)

HRESULT
LastErrorResult(VOID)
{
    DWORD Error = GetLastError();

    return Error ? HRESULT_FROM_WIN32(Error) : E_FAIL;
}

static
HRESULT
RemoveFileName(
    _Inout_ PWSTR Path)
{
    PWSTR Separator = wcsrchr(Path, L'\\');

    if (!Separator || Separator == Path)
        return HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME);
    if (Separator[-1] == L':')
        Separator[1] = UNICODE_NULL;
    else
        *Separator = UNICODE_NULL;
    return S_OK;
}

/* A path that differs from the real one only in case or in short names has no link in it */
static
HRESULT
NamesRealFolder(
    _In_ HANDLE Token,
    _In_ PCWSTR Path,
    _In_ PCWSTR RealFolder,
    _Out_ PBOOL Same)
{
    PWSTR LongPath;
    DWORD Count;

    *Same = CompareStringOrdinal(Path, -1, RealFolder, -1, TRUE) == CSTR_EQUAL;
    if (*Same)
        return S_OK;
    LongPath = HeapAlloc(GetProcessHeap(), 0, APPX_PATH_SIZE * sizeof(WCHAR));
    if (!LongPath)
        return E_OUTOFMEMORY;
    if (!ImpersonateLoggedOnUser(Token))
    {
        HRESULT hr = LastErrorResult();

        HeapFree(GetProcessHeap(), 0, LongPath);
        return hr;
    }
    Count = GetLongPathNameW(Path, LongPath, APPX_PATH_SIZE);
    if (!RevertToSelf())
        TerminateProcess(GetCurrentProcess(), GetLastError());
    *Same = Count && Count < APPX_PATH_SIZE && CompareStringOrdinal(LongPath, -1, RealFolder, -1, TRUE) == CSTR_EQUAL;
    HeapFree(GetProcessHeap(), 0, LongPath);
    return S_OK;
}

/* Reads the manifest as the caller, so the service gives no access the caller does not have */
static
HRESULT
ReadManifestFile(
    _In_ HANDLE Token,
    _In_ PCWSTR Path,
    _Out_writes_(APPX_PATH_SIZE) PWSTR Folder,
    _Out_writes_(APPX_PATH_SIZE) PWSTR RealFolder,
    _Outptr_result_bytebuffer_(*Size) PBYTE *Data,
    _Out_ PDWORD Size)
{
    LARGE_INTEGER Length;
    HRESULT hr = S_OK;
    BOOL Same = FALSE;
    HANDLE File;

    *Data = NULL;
    *Size = 0;
    if (!ImpersonateLoggedOnUser(Token))
        return LastErrorResult();
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                       SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
    if (File == INVALID_HANDLE_VALUE)
        hr = LastErrorResult();
    if (!RevertToSelf())
        TerminateProcess(GetCurrentProcess(), GetLastError());
    if (FAILED(hr))
        return hr;

    if (GetFileType(File) != FILE_TYPE_DISK)
        hr = HRESULT_FROM_WIN32(ERROR_BAD_FILE_TYPE);
    else if (!GetFileSizeEx(File, &Length))
        hr = LastErrorResult();
    else if (Length.QuadPart > APPX_MANIFEST_MAX_SIZE)
        hr = HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
    if (SUCCEEDED(hr))
    {
        *Data = HeapAlloc(GetProcessHeap(), 0, Length.LowPart + 1);
        if (!*Data)
            hr = E_OUTOFMEMORY;
        else if (!ReadFile(File, *Data, Length.LowPart, Size, NULL))
            hr = LastErrorResult();
        else if (*Size != Length.LowPart)
            hr = HRESULT_FROM_WIN32(ERROR_HANDLE_EOF);
    }
    if (SUCCEEDED(hr))
        hr = HRESULT_FROM_WIN32(AppxFinalPath(File, RealFolder));
    CloseHandle(File);
    if (SUCCEEDED(hr))
        hr = RemoveFileName(RealFolder);
    if (SUCCEEDED(hr))
        hr = StringCchCopyW(Folder, APPX_PATH_SIZE, Path);
    if (SUCCEEDED(hr) && SUCCEEDED(RemoveFileName(Folder)))
        hr = NamesRealFolder(Token, Folder, RealFolder, &Same);
    /* The caller could point a link elsewhere later */
    if (SUCCEEDED(hr) && !Same)
        hr = StringCchCopyW(Folder, APPX_PATH_SIZE, RealFolder);
    if (FAILED(hr))
    {
        AppxIndexFree(*Data);
        *Data = NULL;
    }
    return hr;
}

BOOL
AppxIsArchitectureSupported(
    _In_ PCWSTR Architecture)
{
    static const struct
    {
        PCWSTR Name;
        USHORT Machine;
    } Machines[] =
    {
        { L"x86", IMAGE_FILE_MACHINE_I386 },
        { L"x64", IMAGE_FILE_MACHINE_AMD64 },
        { L"arm", IMAGE_FILE_MACHINE_ARMNT },
        { L"arm64", IMAGE_FILE_MACHINE_ARM64 },
        { L"x86a64", IMAGE_FILE_MACHINE_ARM64 },
    };
    MACHINE_ATTRIBUTES Attributes;
    ULONG Index;

    if (!wcscmp(Architecture, L"neutral"))
        return TRUE;
    for (Index = 0; Index < ARRAYSIZE(Machines); Index++)
    {
        if (!wcscmp(Architecture, Machines[Index].Name))
        {
            return SUCCEEDED(GetMachineTypeAttributes(Machines[Index].Machine, &Attributes)) &&
                   (Attributes & UserEnabled);
        }
    }
    return FALSE;
}

static
ULONGLONG
SystemVersion(VOID)
{
    RTL_OSVERSIONINFOW Info = { sizeof(Info) };
    DWORD Revision = 0, Size = sizeof(Revision);

    RtlGetVersion(&Info);
    RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"UBR",
                 RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, NULL, &Revision, &Size);
    return ((ULONGLONG)(USHORT)Info.dwMajorVersion << 48) | ((ULONGLONG)(USHORT)Info.dwMinorVersion << 32) |
           ((ULONGLONG)(USHORT)Info.dwBuildNumber << 16) | (USHORT)Revision;
}

static
HRESULT
BuildNames(
    _Inout_ PDEPLOYMENT Deployment)
{
    PAPPX_MANIFEST Manifest = &Deployment->Manifest;
    UINT32 Length = ARRAYSIZE(Deployment->Family);
    PACKAGE_ID Id = { 0 };
    LONG Error;

    Id.name = Manifest->Name;
    Id.publisher = Manifest->Publisher;
    Error = PackageFamilyNameFromId(&Id, &Length, Deployment->Family);
    if (Error != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(Error);
    if (FAILED(StringCchPrintfW(Deployment->FullName, ARRAYSIZE(Deployment->FullName), L"%s_%s_%s_%s_%s", Manifest->Name,
                                Manifest->Version, Manifest->Architecture, Manifest->ResourceId,
                                wcschr(Deployment->Family, L'_') + 1)) ||
        VerifyPackageFullName(Deployment->FullName) != ERROR_SUCCESS)
    {
        return HRESULT_FROM_WIN32(ERROR_INVALID_NAME);
    }
    return S_OK;
}

static
HRESULT
CheckPackage(
    _Inout_ PDEPLOYMENT Deployment,
    _In_reads_bytes_(Size) const BYTE *Data,
    _In_ DWORD Size,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text)
{
    PAPPX_MANIFEST Manifest = &Deployment->Manifest;
    IStream *Stream;
    HRESULT hr;
    BOOL Enabled = FALSE;
    PCWSTR Reserved;

    if (!NT_SUCCESS(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, NULL, 0, (PBYTE)Data, Size, Deployment->Hash, sizeof(Deployment->Hash))))
        hr = E_FAIL;
    else
        hr = S_OK;
    Stream = SUCCEEDED(hr) ? SHCreateMemStream(Data, Size) : NULL;
    if (!Stream)
        return FAIL(ERROR_INSTALL_FAILED, E_OUTOFMEMORY, L"There is not enough memory to read the package manifest.");
    hr = AppxParseManifest(Stream, Manifest);
    IStream_Release(Stream);
    if (SUCCEEDED(hr))
        hr = BuildNames(Deployment);
    if (FAILED(hr))
        return Fail(APPX_E_INVALID_MANIFEST, hr, Detail, Text, L"The package manifest is not valid (0x%08lX).", hr);

    if (Deployment->Source && wcscmp(Manifest->Publisher, Deployment->Info.Signer))
    {
        return FAIL(ERROR_INSTALL_OPEN_PACKAGE_FAILED, HRESULT_FROM_WIN32(ERROR_BAD_FORMAT),
                    L"The publisher %.400s of the package is not the subject %.400s of the certificate that signed it.",
                    Manifest->Publisher, Deployment->Info.Signer);
    }
    if (wcsstr(Manifest->Publisher, UNSIGNED_PUBLISHER))
    {
        return FAIL_SAME(ERROR_SIGNED_PACKAGE_INVALID_PUBLISHER_NAMESPACE,
                         L"The publisher %s is reserved for unsigned packages.", Manifest->Publisher);
    }
    if (Manifest->Unsupported[0])
    {
        return FAIL(ERROR_INSTALL_FAILED, HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED),
                    L"The package %s uses %s, which is not supported yet.", Deployment->FullName, Manifest->Unsupported);
    }
    if (!Manifest->HasDesktopFamily || Manifest->MinVersion > SystemVersion())
    {
        return FAIL_SAME(ERROR_INSTALL_PREREQUISITE_FAILED, L"The package %s needs another device family or a newer system.",
                         Deployment->FullName);
    }
    if (!AppxIsArchitectureSupported(Manifest->Architecture))
    {
        return FAIL_SAME(ERROR_INSTALL_WRONG_PROCESSOR_ARCHITECTURE, L"The package %s is for the %s architecture.",
                         Deployment->FullName, Manifest->Architecture);
    }
    /* TODO: framework packages; none can be installed yet, so a dependency is always missing */
    if (Manifest->Dependency[0])
    {
        return FAIL_SAME(ERROR_INSTALL_RESOLVE_DEPENDENCY_FAILED, L"The package %s depends on %s, which is not installed.",
                         Deployment->FullName, Manifest->Dependency);
    }
    if (!Deployment->Source && (FAILED(IsDeveloperModeEnabled(&Enabled)) || !Enabled))
    {
        return FAIL_SAME(ERROR_INSTALL_POLICY_FAILURE, L"The package %s is not signed and developer mode is off.",
                         Deployment->FullName);
    }
    Reserved = AppxFindReserved(Manifest);
    if (Reserved)
    {
        return FAIL(ERROR_INSTALL_REGISTRATION_FAILURE, APPX_E_INVALID_MANIFEST,
                    L"The package %s cannot open %s, which is reserved for the system.", Deployment->FullName, Reserved);
    }
    return S_OK;
}

static
HRESULT
LoadUnpacked(
    _Inout_ PDEPLOYMENT Deployment,
    _In_ PCWSTR ManifestPath,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text)
{
    PBYTE Data;
    DWORD Size;
    HRESULT hr;

    hr = ReadManifestFile(Deployment->Token, ManifestPath, Deployment->Folder, Deployment->RealFolder, &Data, &Size);
    if (FAILED(hr))
        return FAIL(ERROR_INSTALL_OPEN_PACKAGE_FAILED, hr, L"The package manifest %s could not be opened (0x%08lX).", ManifestPath, hr);
    hr = CheckPackage(Deployment, Data, Size, Detail, Text);
    AppxIndexFree(Data);
    return hr;
}

static
HRESULT
LoadSigned(
    _Inout_ PDEPLOYMENT Deployment,
    _In_ PCWSTR PackagePath,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text)
{
    HRESULT hr, Reason;

    hr = AppxSourceOpen(Deployment->Token, PackagePath, &Deployment->Source, &Reason);
    if (Reason == HRESULT_FROM_WIN32(ERROR_DISK_FULL))
        return Fail(hr, Reason, Detail, Text, L"There is not enough space on the disk for the package %s.", PackagePath);
    if (Reason == HRESULT_FROM_WIN32(ERROR_INSTALL_PACKAGE_NOT_FOUND))
        return Fail(hr, Reason, Detail, Text, L"The bundle %s has no package for this computer.", PackagePath);
    if (FAILED(hr))
        return Fail(hr, Reason, Detail, Text, L"The package %s could not be opened or its signature is not valid (0x%08lX).", PackagePath, Reason);
    AppxSourceGetInfo(Deployment->Source, &Deployment->Info);
    hr = CheckPackage(Deployment, Deployment->Info.Manifest, Deployment->Info.ManifestSize, Detail, Text);
    if (FAILED(hr))
        return hr;
    hr = AppxStageGetPath(Deployment->FullName, Deployment->Folder, ARRAYSIZE(Deployment->Folder));
    if (FAILED(hr))
        return FAIL(ERROR_INSTALL_FAILED, hr, L"The folder for packages could not be found (0x%08lX).", hr);
    /* Programs get this path, and many do not expect the prefix */
    MoveMemory(Deployment->Folder, Deployment->Folder + 4, (wcslen(Deployment->Folder + 4) + 1) * sizeof(WCHAR));
    return S_OK;
}

static
HRESULT
GetDataFolder(
    _In_ HANDLE Token,
    _In_ PCWSTR Family,
    _Out_writes_(APPX_PATH_SIZE) PWSTR Path)
{
    PWSTR Base;
    HRESULT hr;

    hr = SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, Token, &Base);
    if (FAILED(hr))
        return hr;
    hr = StringCchPrintfW(Path, APPX_PATH_SIZE, L"\\\\?\\%s\\Packages", Base);
    CoTaskMemFree(Base);
    if (SUCCEEDED(hr) && Family[0])
        hr = StringCchCatW(Path, APPX_PATH_SIZE, L"\\");
    return SUCCEEDED(hr) ? StringCchCatW(Path, APPX_PATH_SIZE, Family) : hr;
}

static
HRESULT
MakeFolder(
    _In_ PCWSTR Path,
    _Out_opt_ PBOOL Created)
{
    BOOL Made = CreateDirectoryW(Path, NULL);

    if (Created)
        *Created = Made;
    return Made || GetLastError() == ERROR_ALREADY_EXISTS ? S_OK : LastErrorResult();
}

/* The folder belongs to the user and lies where the user can put links, so only the user's own rights are used on it */
static
HRESULT
ChangeDataFolder(
    _In_ HANDLE Token,
    _In_ PCWSTR Family,
    _In_ BOOL Create,
    _Out_opt_ PBOOL Created)
{
    static const PCWSTR Children[] = { L"\\LocalCache", L"\\LocalState", L"\\RoamingState", L"\\Settings", L"\\TempState" };
    SIZE_T Length;
    HRESULT hr;
    ULONG Index;
    PWSTR Path;

    if (Created)
        *Created = FALSE;
    Path = HeapAlloc(GetProcessHeap(), 0, APPX_PATH_SIZE * sizeof(WCHAR));
    if (!Path)
        return E_OUTOFMEMORY;
    if (!ImpersonateLoggedOnUser(Token))
    {
        hr = LastErrorResult();
        AppxIndexFree(Path);
        return hr;
    }
    if (Create)
    {
        hr = GetDataFolder(Token, L"", Path);
        if (SUCCEEDED(hr))
            hr = MakeFolder(Path, NULL);
        if (SUCCEEDED(hr))
            hr = GetDataFolder(Token, Family, Path);
        if (SUCCEEDED(hr))
            hr = MakeFolder(Path, Created);
        Length = SUCCEEDED(hr) ? wcslen(Path) : 0;
        for (Index = 0; SUCCEEDED(hr) && Index < ARRAYSIZE(Children); Index++)
        {
            Path[Length] = UNICODE_NULL;
            hr = StringCchCatW(Path, APPX_PATH_SIZE, Children[Index]);
            if (SUCCEEDED(hr))
                hr = MakeFolder(Path, NULL);
        }
    }
    else
    {
        hr = GetDataFolder(Token, Family, Path);
        if (SUCCEEDED(hr))
            hr = AppxDeleteTree(Path);
    }
    if (!RevertToSelf())
        TerminateProcess(GetCurrentProcess(), GetLastError());
    AppxIndexFree(Path);
    return hr;
}

LONG
AppxReadCallerSid(
    _In_ HANDLE Token,
    _Out_writes_(APPX_INDEX_NAME_SIZE) PWSTR Sid)
{
    LONG Error;

    if (!ImpersonateLoggedOnUser(Token))
        return GetLastError();
    Error = AppxIndexCurrentUser(Sid);
    if (!RevertToSelf())
        TerminateProcess(GetCurrentProcess(), GetLastError());
    return Error;
}

/* An unpacked package belongs to the user who registered it first, and no other user can register its family */
static
LONG
FindOtherOwner(
    _In_ const DEPLOYMENT *Deployment,
    _Out_ PBOOL Found)
{
    WCHAR Family[APPX_FAMILY_NAME_SIZE];
    PAPPX_NAME_LIST Users, Names;
    ULONG User, Index;
    LONG Error;

    *Found = FALSE;
    Error = AppxIndexListKeys(APPX_INDEX_USERS, &Users);
    if (Error != ERROR_SUCCESS)
        return Error;
    for (User = 0; User < Users->Count && !*Found && Error == ERROR_SUCCESS; User++)
    {
        if (CompareStringOrdinal(Users->Names[User], -1, Deployment->Sid, -1, TRUE) == CSTR_EQUAL)
            continue;
        Error = AppxIndexListUser(Users->Names[User], &Names);
        if (Error != ERROR_SUCCESS)
            break;
        for (Index = 0; Index < Names->Count && !*Found; Index++)
        {
            *Found = AppxNameFamily(Names->Names[Index], Family) &&
                     CompareStringOrdinal(Family, -1, Deployment->Family, -1, TRUE) == CSTR_EQUAL;
        }
        AppxIndexFree(Names);
    }
    AppxIndexFree(Users);
    return Error;
}

static
LONG
FindInstalled(
    _In_ const DEPLOYMENT *Deployment,
    _Out_writes_(APPX_INDEX_NAME_SIZE) PWSTR Installed)
{
    PAPPX_NAME_LIST Names;
    ULONG Index;
    LONG Error;

    Installed[0] = UNICODE_NULL;
    Error = AppxIndexListUser(Deployment->Sid, &Names);
    if (Error != ERROR_SUCCESS)
        return Error;
    for (Index = 0; Index < Names->Count; Index++)
    {
        if (AppxNameSameSlot(Names->Names[Index], Deployment->FullName))
        {
            StringCchCopyW(Installed, APPX_INDEX_NAME_SIZE, Names->Names[Index]);
            break;
        }
    }
    AppxIndexFree(Names);
    return ERROR_SUCCESS;
}

static
BOOL
RunsPackage(
    _In_ HANDLE Process,
    _In_ PCWSTR Sid,
    _In_ PCWSTR FullName)
{
    WCHAR Owner[APPX_INDEX_NAME_SIZE], Running[APPX_FULL_NAME_SIZE];
    UINT32 Length = ARRAYSIZE(Running);
    HANDLE Token;
    LONG Error;

    if (GetPackageFullName(Process, &Length, Running) != ERROR_SUCCESS || _wcsicmp(Running, FullName) ||
        !OpenProcessToken(Process, TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_IMPERSONATE, &Token))
    {
        return FALSE;
    }
    Error = AppxReadCallerSid(Token, Owner);
    CloseHandle(Token);
    return Error == ERROR_SUCCESS && !_wcsicmp(Owner, Sid);
}

/* What Windows 11 gives to a console program, whose window it closes, and to one that it has to terminate, as all of high integrity */
static
UINT
EndCode(
    _In_ HANDLE Process)
{
    union
    {
        TOKEN_MANDATORY_LABEL Label;
        BYTE Buffer[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE];
    } Level;
    SECTION_IMAGE_INFORMATION Image;
    HANDLE Token;
    DWORD Size;
    BOOL Reached;

    if (!NT_SUCCESS(NtQueryInformationProcess(Process, ProcessImageInformation, &Image, sizeof(Image), NULL)) ||
        Image.SubSystemType != IMAGE_SUBSYSTEM_WINDOWS_CUI || !OpenProcessToken(Process, TOKEN_QUERY, &Token))
    {
        return 1;
    }
    Reached = GetTokenInformation(Token, TokenIntegrityLevel, &Level, sizeof(Level), &Size) &&
              *GetSidSubAuthority(Level.Label.Label.Sid, 0) < SECURITY_MANDATORY_HIGH_RID;
    CloseHandle(Token);
    return Reached ? STATUS_CONTROL_C_EXIT : 1;
}

/* FIXME: misses a program whose parent ends in between; Windows 11 has a job for each application */
static
LONG
FindRunning(
    _In_ PCWSTR Sid,
    _In_ PCWSTR FullName,
    _In_ BOOL End,
    _Outptr_result_maybenull_ HANDLE *Running)
{
    DWORD Size = 0, Used, Index, *List = NULL;
    HANDLE Process;

    *Running = NULL;
    do
    {
        AppxIndexFree(List);
        Size += 4096 * sizeof(*List);
        List = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!List)
            return ERROR_NOT_ENOUGH_MEMORY;
        if (!K32EnumProcesses(List, Size, &Used))
        {
            Used = GetLastError();
            AppxIndexFree(List);
            return Used;
        }
    } while (Used == Size);

    for (Index = 0; Index < Used / sizeof(*List); Index++)
    {
        Process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE,
                              List[Index]);
        if (!Process)
            continue;
        if (WaitForSingleObject(Process, 0) == WAIT_TIMEOUT && RunsPackage(Process, Sid, FullName))
        {
            /* TODO: Windows 11 asks the windows of the application to close first */
            if (End)
                TerminateProcess(Process, EndCode(Process));
            if (!*Running)
            {
                *Running = Process;
                continue;
            }
        }
        CloseHandle(Process);
    }
    AppxIndexFree(List);
    return ERROR_SUCCESS;
}

static
LONG
EndRunning(
    _In_ PCWSTR Sid,
    _In_ PCWSTR FullName)
{
    const ULONGLONG Start = GetTickCount64();
    ULONGLONG Spent;
    HANDLE Running;
    LONG Error;

    for (;;)
    {
        Error = FindRunning(Sid, FullName, TRUE, &Running);
        if (Error != ERROR_SUCCESS || !Running)
            return Error;
        Spent = GetTickCount64() - Start;
        if (Spent >= END_TIMEOUT || WaitForSingleObject(Running, END_TIMEOUT - (DWORD)Spent) != WAIT_OBJECT_0)
            Error = ERROR_PACKAGES_IN_USE;
        CloseHandle(Running);
        if (Error != ERROR_SUCCESS)
            return Error;
    }
}

static
LONG
FindFamily(
    _In_ PCWSTR Sid,
    _In_ PCWSTR Family,
    _Out_ PBOOL Found)
{
    WCHAR Other[APPX_FAMILY_NAME_SIZE];
    PAPPX_NAME_LIST Names;
    ULONG Index;
    LONG Error;

    *Found = FALSE;
    Error = AppxIndexListUser(Sid, &Names);
    if (Error != ERROR_SUCCESS)
        return Error;
    for (Index = 0; Index < Names->Count && !*Found; Index++)
    {
        *Found = AppxNameFamily(Names->Names[Index], Other) &&
                 CompareStringOrdinal(Family, -1, Other, -1, TRUE) == CSTR_EQUAL;
    }
    AppxIndexFree(Names);
    return ERROR_SUCCESS;
}

/* Whether the files of a signed package are there. The same version with other contents is another package. */
static
HRESULT
FindFiles(
    _In_ const DEPLOYMENT *Deployment,
    _Out_ PBOOL Found,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text)
{
    BYTE Hash[APPX_BLOCK_MAP_HASH_SIZE];
    LONG Error;

    *Found = AppxIndexReadState(APPX_INDEX_PACKAGES, NULL, Deployment->FullName) == APPX_STATE_READY;
    if (!*Found)
        return S_OK;
    Error = AppxIndexReadBlockMapHash(Deployment->FullName, Hash);
    if (Error == ERROR_SUCCESS && !memcmp(Hash, Deployment->Info.BlockMapHash, sizeof(Hash)))
        return S_OK;
    if (Error != ERROR_SUCCESS && Error != ERROR_FILE_NOT_FOUND)
    {
        return FAIL(ERROR_INSTALL_REGISTRATION_FAILURE, HRESULT_FROM_WIN32(Error),
                    L"The package index could not be read (error %ld).", Error);
    }
    return FAIL_SAME(ERROR_PACKAGE_ALREADY_EXISTS, L"The package %s is already installed with other contents.", Deployment->FullName);
}

/* An installed package can be registered over once none of its applications runs. Returns S_FALSE when they are to be closed first. */
static
HRESULT
ReleasePackage(
    _Inout_ PDEPLOYMENT Deployment,
    _In_ PCWSTR Installed,
    _In_ DWORD Options,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text)
{
    HANDLE Running;
    LONG Error;

    Error = FindRunning(Deployment->Sid, Installed, FALSE, &Running);
    if (Error == ERROR_SUCCESS && Running)
    {
        CloseHandle(Running);
        if ((Options & (OPTION_FORCE_SHUTDOWN | OPTION_FORCE_TARGET_SHUTDOWN)) && Deployment->Closings < END_TRIES)
        {
            StringCchCopyW(Deployment->OldName, ARRAYSIZE(Deployment->OldName), Installed);
            Deployment->Closings++;
            Deployment->Need = NeedClosed;
            return S_FALSE;
        }
        return FAIL_SAME(ERROR_PACKAGES_IN_USE, L"The applications of the package %s need to be closed first.", Installed);
    }
    if (Error != ERROR_SUCCESS)
    {
        return FAIL(ERROR_INSTALL_REGISTRATION_FAILURE, HRESULT_FROM_WIN32(Error),
                    L"The running applications could not be read (error %ld).", Error);
    }
    return S_OK;
}

static
HRESULT
RegisterExtensions(
    _In_ const DEPLOYMENT *Deployment,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text)
{
    LONG Error = AppxExtensionsRegister(Deployment->Token, Deployment->FullName, Deployment->Folder, &Deployment->Manifest);

    if (Error == ERROR_SUCCESS)
        return S_OK;
    return FAIL(ERROR_INSTALL_REGISTRATION_FAILURE, HRESULT_FROM_WIN32(Error),
                L"The file types and protocols of the package %s could not be registered (error %ld).", Deployment->FullName, Error);
}

static
HRESULT
RegisterAliases(
    _In_ const DEPLOYMENT *Deployment,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text)
{
    LONG Error = AppxAliasesRegister(Deployment->Token, Deployment->Sid, Deployment->FullName, Deployment->Folder,
                                     &Deployment->Manifest);

    if (Error == ERROR_SUCCESS)
        return S_OK;
    return FAIL(ERROR_INSTALL_REGISTRATION_FAILURE, HRESULT_FROM_WIN32(Error),
                L"The command names of the package %s could not be registered (error %ld).", Deployment->FullName, Error);
}

/* Returns S_FALSE, having registered nothing, when Need has to be done first */
static
HRESULT
RegisterLocked(
    _Inout_ PDEPLOYMENT Deployment,
    _In_ DWORD Options,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text)
{
    APPX_INDEX_ENTRY Entry = { Deployment->FullName, Deployment->Folder, &Deployment->Manifest };
    WCHAR Installed[APPX_INDEX_NAME_SIZE];
    ULARGE_INTEGER Time;
    FILETIME Now;
    PWSTR Path;
    BOOL Found = FALSE;
    HRESULT hr;
    LONG Error;

    Error = AppxIndexRecover();
    if (Error == ERROR_SUCCESS && !Deployment->Source)
        Error = FindOtherOwner(Deployment, &Found);
    if (Error == ERROR_SUCCESS && Found)
    {
        return FAIL_SAME(ERROR_PACKAGE_ALREADY_EXISTS, L"Another user has already registered an unpacked version of %s.",
                         Deployment->Manifest.Name);
    }
    if (Error == ERROR_SUCCESS)
        Error = FindInstalled(Deployment, Installed);
    if (Error == ERROR_SUCCESS && !Installed[0])
        Error = FindFamily(Deployment->Sid, Deployment->Family, &Found);
    if (Error == ERROR_SUCCESS && !Installed[0] && Found)
    {
        return FAIL_SAME(ERROR_INSTALL_RESOLVE_DEPENDENCY_FAILED,
                         L"The package %s cannot be registered next to another package of the same name.", Deployment->FullName);
    }
    if (Error != ERROR_SUCCESS)
    {
        return FAIL(ERROR_INSTALL_REGISTRATION_FAILURE, HRESULT_FROM_WIN32(Error),
                    L"The package index could not be read (error %ld).", Error);
    }

    if (Installed[0] && AppxNameVersion(Installed) > AppxNameVersion(Deployment->FullName))
    {
        return FAIL_SAME(ERROR_INSTALL_PACKAGE_DOWNGRADE, L"The package %s cannot replace the newer %s.",
                         Deployment->FullName, Installed);
    }
    if (Deployment->Source)
    {
        hr = FindFiles(Deployment, &Found, Detail, Text);
        if (FAILED(hr))
            return hr;
        if (!Found && !Deployment->StagedFolder)
        {
            Deployment->Need = NeedFiles;
            return S_FALSE;
        }
        if (CompareStringOrdinal(Installed, -1, Deployment->FullName, -1, TRUE) == CSTR_EQUAL)
        {
            Deployment->Registered = TRUE;
            return RegisterExtensions(Deployment, Detail, Text);
        }
        Entry.BlockMapHash = Deployment->Info.BlockMapHash;
        Entry.StagedFolder = Deployment->StagedFolder;
    }
    else if (CompareStringOrdinal(Installed, -1, Deployment->FullName, -1, TRUE) == CSTR_EQUAL)
    {
        if (!Deployment->FolderCompared)
        {
            Error = AppxIndexReadString(Installed, APPX_VALUE_PATH, &Path);
            if (Error == ERROR_SUCCESS)
            {
                hr = StringCchCopyW(Deployment->OldFolder, ARRAYSIZE(Deployment->OldFolder), Path);
                AppxIndexFree(Path);
                if (FAILED(hr))
                    Error = ERROR_FILENAME_EXCED_RANGE;
            }
            if (Error != ERROR_SUCCESS)
            {
                return FAIL(ERROR_INSTALL_REGISTRATION_FAILURE, HRESULT_FROM_WIN32(Error),
                            L"The package index could not be read (error %ld).", Error);
            }
            Deployment->Need = NeedFolderName;
            return S_FALSE;
        }
        Found = Deployment->SameFolder;
        if (Found && !AppxIndexSameManifest(Installed, Deployment->Hash))
        {
            return FAIL_SAME(ERROR_PACKAGE_ALREADY_EXISTS,
                             L"The package %s is already registered with other contents. Raise its version or remove it first.",
                             Installed);
        }
        hr = ReleasePackage(Deployment, Installed, Options, Detail, Text);
        if (hr != S_OK)
            return hr;
        /* Repeating the registration repairs one that was interrupted */
        Deployment->Registered = Found;
        return Deployment->Registered ? RegisterExtensions(Deployment, Detail, Text) : hr;
    }

    Deployment->Update = Installed[0] != UNICODE_NULL;
    if (!Deployment->DataReady)
    {
        Deployment->Need = NeedData;
        return S_FALSE;
    }
    if (Installed[0])
    {
        hr = ReleasePackage(Deployment, Installed, Options, Detail, Text);
        if (hr != S_OK)
            return hr;
    }

    CopyMemory(Entry.ManifestHash, Deployment->Hash, sizeof(Entry.ManifestHash));
    GetSystemTimeAsFileTime(&Now);
    Time.LowPart = Now.dwLowDateTime;
    Time.HighPart = Now.dwHighDateTime;
    Error = AppxIndexUpdate(Deployment->Sid, &Entry, Installed[0] ? Installed : NULL, Time.QuadPart);
    if (Error != ERROR_SUCCESS)
    {
        return FAIL(ERROR_INSTALL_REGISTRATION_FAILURE, HRESULT_FROM_WIN32(Error),
                    L"The package %s could not be registered (0x%08lX).", Deployment->FullName, HRESULT_FROM_WIN32(Error));
    }
    assert(AppxIndexHasUser(Deployment->Sid, Deployment->FullName));
    Deployment->Registered = TRUE;
    Deployment->Added = !Deployment->Update;
    return RegisterExtensions(Deployment, Detail, Text);
}

/* Takes the lock when none of the applications runs any more */
static
LONG
EndRunningAndLock(
    _In_ PCWSTR Sid,
    _In_ PCWSTR FullName)
{
    ULONG Tries;
    HANDLE Running;
    LONG Error;

    for (Tries = 0; Tries < END_TRIES; Tries++)
    {
        Error = EndRunning(Sid, FullName);
        if (Error != ERROR_SUCCESS)
            return Error;
        AcquireSRWLockExclusive(&AppxDeploymentLock);
        /* One may have been started since */
        Error = FindRunning(Sid, FullName, FALSE, &Running);
        if (Error == ERROR_SUCCESS && !Running)
            return ERROR_SUCCESS;
        ReleaseSRWLockExclusive(&AppxDeploymentLock);
        if (Error != ERROR_SUCCESS)
            return Error;
        CloseHandle(Running);
    }
    return ERROR_PACKAGES_IN_USE;
}

static
VOID
UndoRegistration(
    _In_ const DEPLOYMENT *Deployment)
{
    LONG Error;

    AppxAliasesRemove(Deployment->Token, Deployment->Sid, Deployment->FullName);
    /* An application may have been started as soon as the package was registered */
    Error = EndRunningAndLock(Deployment->Sid, Deployment->FullName);
    if (Error != ERROR_SUCCESS)
    {
        DbgPrint("AppXSvc: the applications of %S were not closed (error %ld)\n", Deployment->FullName, Error);
        AcquireSRWLockExclusive(&AppxDeploymentLock);
    }
    AppxExtensionsRemove(Deployment->Token, Deployment->FullName);
    AppxIndexUnregister(Deployment->Sid, Deployment->FullName);
    ReleaseSRWLockExclusive(&AppxDeploymentLock);
}

static
HRESULT
ExtractPackage(
    _Inout_ PDEPLOYMENT Deployment,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text)
{
    HRESULT hr;

    hr = AppxStageExtract(Deployment->Source, Deployment->FullName, &Deployment->StagedFolder);
    if (hr == HRESULT_FROM_WIN32(ERROR_DISK_FULL))
        return FAIL(ERROR_INSTALL_OUT_OF_DISK_SPACE, hr, L"There is not enough space on the disk for the package %s.", Deployment->FullName);
    if (hr == APPX_E_BLOCK_HASH_INVALID || hr == APPX_E_CORRUPT_CONTENT)
        return Fail(hr, hr, Detail, Text, L"The contents of the package %s are damaged (0x%08lX).", Deployment->FullName, hr);
    if (FAILED(hr))
        return FAIL(ERROR_INSTALL_FAILED, hr, L"The files of the package %s could not be written (0x%08lX).", Deployment->FullName, hr);
    return S_OK;
}

static
HRESULT
Prepare(
    _Inout_ PDEPLOYMENT Deployment,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text)
{
    HRESULT hr;
    LONG Error;

    switch (Deployment->Need)
    {
        case NeedClosed:
            Error = EndRunning(Deployment->Sid, Deployment->OldName);
            if (Error == ERROR_SUCCESS)
                return S_OK;
            if (Error == ERROR_PACKAGES_IN_USE)
            {
                return FAIL_SAME(ERROR_PACKAGES_IN_USE, L"The applications of the package %s need to be closed first.",
                                 Deployment->OldName);
            }
            return FAIL(ERROR_INSTALL_REGISTRATION_FAILURE, HRESULT_FROM_WIN32(Error),
                        L"The running applications could not be read (error %ld).", Error);

        case NeedFiles:
            assert(Deployment->Source && !Deployment->StagedFolder);
            return ExtractPackage(Deployment, Detail, Text);

        case NeedData:
            assert(!Deployment->DataReady);
            hr = ChangeDataFolder(Deployment->Token, Deployment->Family, TRUE, &Deployment->DataCreated);
            Deployment->DataReady = TRUE;
            if (SUCCEEDED(hr))
                return S_OK;
            return FAIL(ERROR_INSTALL_REGISTRATION_FAILURE, hr, L"The package %s could not be registered (0x%08lX).",
                        Deployment->FullName, hr);

        default:
            assert(Deployment->Need == NeedFolderName && !Deployment->FolderCompared);
            hr = NamesRealFolder(Deployment->Token, Deployment->OldFolder, Deployment->RealFolder, &Deployment->SameFolder);
            Deployment->FolderCompared = TRUE;
            if (SUCCEEDED(hr))
                return S_OK;
            return FAIL(ERROR_INSTALL_REGISTRATION_FAILURE, hr, L"The folder of the package %s could not be checked (0x%08lX).",
                        Deployment->FullName, hr);
    }
}

/*
 * A user waits for the end of their other deployment. Nobody can fill the disk with many copies at once, and what is read
 * about the packages of the user stays true while the lock is not held.
 */
static
VOID
EnterUser(
    _Out_ PDEPLOYING_USER User,
    _In_ PCWSTR Sid)
{
    PLIST_ENTRY Entry;

    User->Sid = Sid;
    AcquireSRWLockExclusive(&DeployingLock);
    for (Entry = DeployingUsers.Flink; Entry != &DeployingUsers; Entry = Entry->Flink)
    {
        if (!wcscmp(CONTAINING_RECORD(Entry, DEPLOYING_USER, Entry)->Sid, Sid))
        {
            SleepConditionVariableSRW(&DeployingChanged, &DeployingLock, INFINITE, 0);
            Entry = &DeployingUsers;
        }
    }
    InsertTailList(&DeployingUsers, &User->Entry);
    ReleaseSRWLockExclusive(&DeployingLock);
}

static
VOID
LeaveUser(
    _In_ PDEPLOYING_USER User)
{
    AcquireSRWLockExclusive(&DeployingLock);
    RemoveEntryList(&User->Entry);
    ReleaseSRWLockExclusive(&DeployingLock);
    WakeAllConditionVariable(&DeployingChanged);
}

static
HRESULT
Deploy(
    _In_ HANDLE Token,
    _In_ PCWSTR Path,
    _In_ BOOL Signed,
    _In_ DWORD Options,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text)
{
    PDEPLOYMENT Deployment;
    DEPLOYING_USER User = { { NULL } };
    HRESULT hr;
    LONG Error;

    Deployment = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Deployment));
    if (!Deployment)
        return FAIL(ERROR_INSTALL_FAILED, E_OUTOFMEMORY, L"There is not enough memory to register the package.");
    Deployment->Token = Token;
    Error = AppxReadCallerSid(Token, Deployment->Sid);
    if (Error != ERROR_SUCCESS)
        hr = FAIL(ERROR_INSTALL_FAILED, HRESULT_FROM_WIN32(Error), L"The calling user could not be read (error %ld).", Error);
    else
    {
        EnterUser(&User, Deployment->Sid);
        hr = Signed ? LoadSigned(Deployment, Path, Detail, Text) : LoadUnpacked(Deployment, Path, Detail, Text);
    }
    while (SUCCEEDED(hr))
    {
        AcquireSRWLockExclusive(&AppxDeploymentLock);
        hr = RegisterLocked(Deployment, Options, Detail, Text);
        ReleaseSRWLockExclusive(&AppxDeploymentLock);
        if (hr != S_FALSE)
            break;
        hr = Prepare(Deployment, Detail, Text);
    }
    if (SUCCEEDED(hr) && Deployment->Registered)
        hr = RegisterAliases(Deployment, Detail, Text);
    /* An update stays, since the older version is gone by now */
    if (FAILED(hr) && Deployment->Added)
        UndoRegistration(Deployment);
    if (FAILED(hr) && Deployment->DataCreated && !Deployment->Update)
        ChangeDataFolder(Token, Deployment->Family, FALSE, NULL);
    /* Nothing is left there once the package is installed. The next deployment of the user waits for this, so copies do not pile up. */
    AppxStageDiscard(Deployment->StagedFolder);
    AppxSourceClose(Deployment->Source);
    if (User.Sid)
        LeaveUser(&User);
    AppxFreeManifest(&Deployment->Manifest);
    HeapFree(GetProcessHeap(), 0, Deployment);
    return hr;
}

HRESULT
AppxDeployRegister(
    _In_ HANDLE Token,
    _In_ PCWSTR ManifestPath,
    _In_ DWORD Options,
    _Out_ HRESULT *Detail,
    _Outptr_result_maybenull_ PWSTR *Text)
{
    *Detail = S_OK;
    *Text = NULL;
    if (!(Options & OPTION_DEVELOPMENT_MODE))
        return FAIL(ERROR_INSTALL_FAILED, E_INVALIDARG, L"An unpacked package is registered in development mode only.");
    if (Options & ~REGISTER_OPTIONS)
    {
        return FAIL(ERROR_INSTALL_FAILED, HRESULT_FROM_WIN32(ERROR_DEPLOYMENT_OPTION_NOT_SUPPORTED),
                    L"The deployment options 0x%lX are not supported.", Options & ~REGISTER_OPTIONS);
    }
    return Deploy(Token, ManifestPath, FALSE, Options, Detail, Text);
}

HRESULT
AppxDeployAdd(
    _In_ HANDLE Token,
    _In_ PCWSTR PackagePath,
    _In_ DWORD Options,
    _Out_ HRESULT *Detail,
    _Outptr_result_maybenull_ PWSTR *Text)
{
    *Detail = S_OK;
    *Text = NULL;
    if (Options & ~ADD_OPTIONS)
    {
        return FAIL(ERROR_INSTALL_FAILED, HRESULT_FROM_WIN32(ERROR_DEPLOYMENT_OPTION_NOT_SUPPORTED),
                    L"The deployment options 0x%lX are not supported.", Options & ~ADD_OPTIONS);
    }
    return Deploy(Token, PackagePath, TRUE, Options, Detail, Text);
}

/* Tells whether the user has no other package of the family, whose data is no longer needed then */
static
HRESULT
RemoveLocked(
    _In_ HANDLE Token,
    _In_ PCWSTR Sid,
    _In_ PCWSTR FullName,
    _In_ PCWSTR Family,
    _Out_ PBOOL Last,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text)
{
    BOOL InUse;
    LONG Error;

    *Last = FALSE;
    Error = AppxExtensionsRemove(Token, FullName);
    if (Error != ERROR_SUCCESS)
        DbgPrint("AppXSvc: the file types and protocols of %S were not removed completely (error %ld)\n", FullName, Error);
    Error = AppxIndexUnregister(Sid, FullName);
    if (Error != ERROR_SUCCESS && AppxIndexHasUser(Sid, FullName))
    {
        return FAIL(ERROR_INSTALL_DEREGISTRATION_FAILURE, HRESULT_FROM_WIN32(Error),
                    L"The package %s could not be removed (error %ld).", FullName, Error);
    }

    *Last = FindFamily(Sid, Family, &InUse) == ERROR_SUCCESS && !InUse;
    return S_OK;
}

HRESULT
AppxDeployRemove(
    _In_ HANDLE Token,
    _In_ PCWSTR FullName,
    _In_ DWORD Options,
    _Out_ HRESULT *Detail,
    _Outptr_result_maybenull_ PWSTR *Text)
{
    WCHAR Sid[APPX_INDEX_NAME_SIZE], Family[APPX_FAMILY_NAME_SIZE];
    DEPLOYING_USER User;
    HRESULT hr;
    LONG Error;
    BOOL Installed, Last = FALSE;

    *Detail = S_OK;
    *Text = NULL;
    if (wcslen(FullName) >= APPX_FULL_NAME_SIZE || VerifyPackageFullName(FullName) != ERROR_SUCCESS ||
        !AppxNameFamily(FullName, Family))
        return FAIL(ERROR_REMOVE_FAILED, E_INVALIDARG, L"The package name is not valid.");
    /* TODO: RemoveForAllUsers */
    if (Options & ~OPTION_PRESERVE_DATA)
    {
        return FAIL(ERROR_REMOVE_FAILED, HRESULT_FROM_WIN32(ERROR_DEPLOYMENT_OPTION_NOT_SUPPORTED),
                    L"The removal options 0x%lX are not supported.", Options & ~OPTION_PRESERVE_DATA);
    }
    Error = AppxReadCallerSid(Token, Sid);
    if (Error != ERROR_SUCCESS)
        return FAIL(ERROR_REMOVE_FAILED, HRESULT_FROM_WIN32(Error), L"The calling user could not be read (error %ld).", Error);

    EnterUser(&User, Sid);
    AcquireSRWLockShared(&AppxDeploymentLock);
    Installed = AppxIndexHasUser(Sid, FullName);
    ReleaseSRWLockShared(&AppxDeploymentLock);
    if (!Installed)
    {
        LeaveUser(&User);
        return FAIL_SAME(ERROR_INSTALL_PACKAGE_NOT_FOUND, L"The package %s is not installed for the current user.", FullName);
    }

    Error = EndRunning(Sid, FullName);
    if (Error == ERROR_SUCCESS)
    {
        /*
         * Before the package is gone, so that a removal that is interrupted can be repeated.
         * One that fails leaves the package without its command names until it is repeated or the package is registered again.
         */
        Error = AppxAliasesRemove(Token, Sid, FullName);
        if (Error != ERROR_SUCCESS)
            DbgPrint("AppXSvc: the command names of %S were not removed completely (error %ld)\n", FullName, Error);
        Error = EndRunningAndLock(Sid, FullName);
    }
    if (Error == ERROR_SUCCESS)
    {
        hr = RemoveLocked(Token, Sid, FullName, Family, &Last, Detail, Text);
        ReleaseSRWLockExclusive(&AppxDeploymentLock);
    }
    else
    {
        hr = FAIL(ERROR_INSTALL_DEREGISTRATION_FAILURE, HRESULT_FROM_WIN32(Error),
                  L"The applications of the package %s could not be closed (error %ld).", FullName, Error);
    }
    /* The package is gone by now, so a file that cannot be deleted stays behind and does not fail the removal */
    if (SUCCEEDED(hr) && Last && !(Options & OPTION_PRESERVE_DATA) && FAILED(ChangeDataFolder(Token, Family, FALSE, NULL)))
        DbgPrint("AppXSvc: the data folder of %S was not deleted completely\n", Family);
    LeaveUser(&User);
    return hr;
}
