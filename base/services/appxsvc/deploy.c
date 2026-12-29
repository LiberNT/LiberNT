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

/* The publisher attribute that marks an unsigned package, from "Create an unsigned MSIX package" on Microsoft Learn */
#define UNSIGNED_PUBLISHER L"OID.2.25.311729368913984317654407730594956997722=1"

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
} DEPLOYMENT, *PDEPLOYMENT;

SRWLOCK AppxDeploymentLock = SRWLOCK_INIT;

#define END_TIMEOUT 5000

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

static
BOOL
IsArchitectureSupported(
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
LoadPackage(
    _Inout_ PDEPLOYMENT Deployment,
    _In_ PCWSTR ManifestPath,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text)
{
    PAPPX_MANIFEST Manifest = &Deployment->Manifest;
    IStream *Stream;
    PBYTE Data;
    DWORD Size;
    HRESULT hr;
    BOOL Enabled = FALSE;
    PCWSTR Reserved;

    hr = ReadManifestFile(Deployment->Token, ManifestPath, Deployment->Folder, Deployment->RealFolder, &Data, &Size);
    if (FAILED(hr))
        return FAIL(ERROR_INSTALL_OPEN_PACKAGE_FAILED, hr, L"The package manifest %s could not be opened (0x%08lX).", ManifestPath, hr);

    if (!NT_SUCCESS(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, NULL, 0, Data, Size, Deployment->Hash, sizeof(Deployment->Hash))))
        hr = E_FAIL;
    Stream = SUCCEEDED(hr) ? SHCreateMemStream(Data, Size) : NULL;
    AppxIndexFree(Data);
    if (!Stream)
        return FAIL(ERROR_INSTALL_FAILED, E_OUTOFMEMORY, L"There is not enough memory to read the package manifest.");
    hr = AppxParseManifest(Stream, Manifest);
    IStream_Release(Stream);
    if (SUCCEEDED(hr))
        hr = BuildNames(Deployment);
    if (FAILED(hr))
        return Fail(APPX_E_INVALID_MANIFEST, hr, Detail, Text, L"The package manifest is not valid (0x%08lX).", hr);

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
    if (!IsArchitectureSupported(Manifest->Architecture))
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
    if (FAILED(IsDeveloperModeEnabled(&Enabled)) || !Enabled)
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

/* Empties the tree without recursion, which its depth could exhaust, and removes a link instead of following it */
static
HRESULT
DeleteTree(
    _Inout_updates_(APPX_PATH_SIZE) PWSTR Path)
{
    const SIZE_T Root = wcslen(Path);
    WIN32_FIND_DATAW Data;
    HRESULT hr = S_OK;
    SIZE_T Length;
    BOOL Entered;
    HANDLE Find;

    Data.dwFileAttributes = GetFileAttributesW(Path);
    if (Data.dwFileAttributes == INVALID_FILE_ATTRIBUTES)
        return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND ? S_OK : LastErrorResult();
    if (Data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
        return RemoveDirectoryW(Path) ? S_OK : LastErrorResult();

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
            return LastErrorResult();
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
            if (!((Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(Path) : DeleteFileW(Path)))
                hr = LastErrorResult();
            Path[Length] = UNICODE_NULL;
        } while (SUCCEEDED(hr) && FindNextFileW(Find, &Data));
        FindClose(Find);
        if (FAILED(hr))
            return hr;
        if (Entered)
            continue;
        if (!RemoveDirectoryW(Path))
            return LastErrorResult();
        if (Length == Root)
            return S_OK;
        *wcsrchr(Path, L'\\') = UNICODE_NULL;
    }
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
            hr = DeleteTree(Path);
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

/* An installed package can be registered over once none of its applications runs */
static
HRESULT
ReleasePackage(
    _In_ const DEPLOYMENT *Deployment,
    _In_ PCWSTR Installed,
    _In_ DWORD Options,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text)
{
    HANDLE Running;
    LONG Error;

    if (Options & (OPTION_FORCE_SHUTDOWN | OPTION_FORCE_TARGET_SHUTDOWN))
        Error = EndRunning(Deployment->Sid, Installed);
    else
    {
        Error = FindRunning(Deployment->Sid, Installed, FALSE, &Running);
        if (Error == ERROR_SUCCESS && Running)
        {
            CloseHandle(Running);
            Error = ERROR_PACKAGES_IN_USE;
        }
    }
    if (Error == ERROR_PACKAGES_IN_USE)
        return FAIL_SAME(ERROR_PACKAGES_IN_USE, L"The applications of the package %s need to be closed first.", Installed);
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
    {
        Error = AppxAliasesRegister(Deployment->Token, Deployment->Sid, Deployment->FullName, Deployment->Folder,
                                    &Deployment->Manifest);
        if (Error == ERROR_SUCCESS)
            return S_OK;
        return FAIL(ERROR_INSTALL_REGISTRATION_FAILURE, HRESULT_FROM_WIN32(Error),
                    L"The command names of the package %s could not be registered (error %ld).", Deployment->FullName, Error);
    }
    return FAIL(ERROR_INSTALL_REGISTRATION_FAILURE, HRESULT_FROM_WIN32(Error),
                L"The file types and protocols of the package %s could not be registered (error %ld).", Deployment->FullName, Error);
}

static
HRESULT
RegisterLocked(
    _In_ const DEPLOYMENT *Deployment,
    _In_ DWORD Options,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text)
{
    APPX_INDEX_ENTRY Entry = { Deployment->FullName, Deployment->Folder, &Deployment->Manifest };
    WCHAR Installed[APPX_INDEX_NAME_SIZE];
    ULARGE_INTEGER Time;
    FILETIME Now;
    PWSTR Path;
    BOOL Found, Created;
    HRESULT hr;
    LONG Error;

    Error = AppxIndexRecover();
    if (Error == ERROR_SUCCESS)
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
    if (CompareStringOrdinal(Installed, -1, Deployment->FullName, -1, TRUE) == CSTR_EQUAL)
    {
        Error = AppxIndexReadString(Installed, APPX_VALUE_PATH, &Path);
        if (Error != ERROR_SUCCESS)
        {
            return FAIL(ERROR_INSTALL_REGISTRATION_FAILURE, HRESULT_FROM_WIN32(Error),
                        L"The package index could not be read (error %ld).", Error);
        }
        hr = NamesRealFolder(Deployment->Token, Path, Deployment->RealFolder, &Found);
        AppxIndexFree(Path);
        if (FAILED(hr))
        {
            return FAIL(ERROR_INSTALL_REGISTRATION_FAILURE, hr, L"The folder of the package %s could not be checked (0x%08lX).",
                        Installed, hr);
        }
        if (Found && !AppxIndexSameManifest(Installed, Deployment->Hash))
        {
            return FAIL_SAME(ERROR_PACKAGE_ALREADY_EXISTS,
                             L"The package %s is already registered with other contents. Raise its version or remove it first.",
                             Installed);
        }
        hr = ReleasePackage(Deployment, Installed, Options, Detail, Text);
        /* Repeating the registration repairs one that was interrupted */
        return SUCCEEDED(hr) && Found ? RegisterExtensions(Deployment, Detail, Text) : hr;
    }

    if (Installed[0])
    {
        hr = ReleasePackage(Deployment, Installed, Options, Detail, Text);
        if (FAILED(hr))
            return hr;
    }

    hr = ChangeDataFolder(Deployment->Token, Deployment->Family, TRUE, &Created);
    if (SUCCEEDED(hr))
    {
        CopyMemory(Entry.ManifestHash, Deployment->Hash, sizeof(Entry.ManifestHash));
        GetSystemTimeAsFileTime(&Now);
        Time.LowPart = Now.dwLowDateTime;
        Time.HighPart = Now.dwHighDateTime;
        Error = AppxIndexUpdate(Deployment->Sid, &Entry, Installed[0] ? Installed : NULL, Time.QuadPart);
        if (Error != ERROR_SUCCESS)
            hr = HRESULT_FROM_WIN32(Error);
    }
    if (FAILED(hr))
    {
        if (Created)
            ChangeDataFolder(Deployment->Token, Deployment->Family, FALSE, NULL);
        return FAIL(ERROR_INSTALL_REGISTRATION_FAILURE, hr, L"The package %s could not be registered (0x%08lX).",
                    Deployment->FullName, hr);
    }
    assert(AppxIndexHasUser(Deployment->Sid, Deployment->FullName));

    hr = RegisterExtensions(Deployment, Detail, Text);
    /* An update stays, since the older version is gone by now */
    if (FAILED(hr) && !Installed[0])
    {
        AppxAliasesRemove(Deployment->Token, Deployment->Sid, Deployment->FullName);
        AppxExtensionsRemove(Deployment->Token, Deployment->FullName);
        AppxIndexUnregister(Deployment->Sid, Deployment->FullName);
        if (Created)
            ChangeDataFolder(Deployment->Token, Deployment->Family, FALSE, NULL);
    }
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
    PDEPLOYMENT Deployment;
    HRESULT hr;
    LONG Error;

    *Detail = S_OK;
    *Text = NULL;
    if (!(Options & OPTION_DEVELOPMENT_MODE))
        return FAIL(ERROR_INSTALL_FAILED, E_INVALIDARG, L"An unpacked package is registered in development mode only.");
    if (Options & ~REGISTER_OPTIONS)
    {
        return FAIL(ERROR_INSTALL_FAILED, HRESULT_FROM_WIN32(ERROR_DEPLOYMENT_OPTION_NOT_SUPPORTED),
                    L"The deployment options 0x%lX are not supported.", Options & ~REGISTER_OPTIONS);
    }

    Deployment = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Deployment));
    if (!Deployment)
        return FAIL(ERROR_INSTALL_FAILED, E_OUTOFMEMORY, L"There is not enough memory to register the package.");
    Deployment->Token = Token;
    Error = AppxReadCallerSid(Token, Deployment->Sid);
    if (Error != ERROR_SUCCESS)
        hr = FAIL(ERROR_INSTALL_FAILED, HRESULT_FROM_WIN32(Error), L"The calling user could not be read (error %ld).", Error);
    else
        hr = LoadPackage(Deployment, ManifestPath, Detail, Text);
    if (SUCCEEDED(hr))
    {
        AcquireSRWLockExclusive(&AppxDeploymentLock);
        hr = RegisterLocked(Deployment, Options, Detail, Text);
        ReleaseSRWLockExclusive(&AppxDeploymentLock);
    }
    AppxFreeManifest(&Deployment->Manifest);
    HeapFree(GetProcessHeap(), 0, Deployment);
    return hr;
}

static
HRESULT
RemoveLocked(
    _In_ HANDLE Token,
    _In_ PCWSTR Sid,
    _In_ PCWSTR FullName,
    _In_ DWORD Options,
    _Out_ HRESULT *Detail,
    _Inout_ PWSTR *Text)
{
    WCHAR Family[APPX_FAMILY_NAME_SIZE];
    BOOL InUse;
    LONG Error;

    if (!AppxIndexHasUser(Sid, FullName))
        return FAIL_SAME(ERROR_INSTALL_PACKAGE_NOT_FOUND, L"The package %s is not installed for the current user.", FullName);
    Error = EndRunning(Sid, FullName);
    if (Error != ERROR_SUCCESS)
    {
        return FAIL(ERROR_INSTALL_DEREGISTRATION_FAILURE, HRESULT_FROM_WIN32(Error),
                    L"The applications of the package %s could not be closed (error %ld).", FullName, Error);
    }
    Error = AppxAliasesRemove(Token, Sid, FullName);
    if (Error != ERROR_SUCCESS)
        DbgPrint("AppXSvc: the command names of %S were not removed completely (error %ld)\n", FullName, Error);
    Error = AppxExtensionsRemove(Token, FullName);
    if (Error != ERROR_SUCCESS)
        DbgPrint("AppXSvc: the file types and protocols of %S were not removed completely (error %ld)\n", FullName, Error);
    Error = AppxIndexUnregister(Sid, FullName);
    if (Error != ERROR_SUCCESS && AppxIndexHasUser(Sid, FullName))
    {
        return FAIL(ERROR_INSTALL_DEREGISTRATION_FAILURE, HRESULT_FROM_WIN32(Error),
                    L"The package %s could not be removed (error %ld).", FullName, Error);
    }

    if (!(Options & OPTION_PRESERVE_DATA) && AppxNameFamily(FullName, Family) &&
        FindFamily(Sid, Family, &InUse) == ERROR_SUCCESS)
    {
        /* The package is gone by now, so a file that cannot be deleted stays behind and does not fail the removal */
        if (!InUse && FAILED(ChangeDataFolder(Token, Family, FALSE, NULL)))
            DbgPrint("AppXSvc: the data folder of %S was not deleted completely\n", Family);
    }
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
    WCHAR Sid[APPX_INDEX_NAME_SIZE];
    HRESULT hr;
    LONG Error;

    *Detail = S_OK;
    *Text = NULL;
    if (wcslen(FullName) >= APPX_FULL_NAME_SIZE || VerifyPackageFullName(FullName) != ERROR_SUCCESS)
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

    AcquireSRWLockExclusive(&AppxDeploymentLock);
    hr = RemoveLocked(Token, Sid, FullName, Options, Detail, Text);
    ReleaseSRWLockExclusive(&AppxDeploymentLock);
    return hr;
}
