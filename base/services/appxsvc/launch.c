/*
 * PROJECT:     LiberNT AppX Deployment Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Starts an application of a package with the identity of the package
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxsvc.h"
#define NTOS_MODE_USER
#include <ndk/rtlfuncs.h>
#include <ndk/sefuncs.h>
#include <userenv.h>

/* TOKEN_SECURITY_ATTRIBUTES_AND_OPERATION_INFORMATION and what it points at, from phnt ntseapi.h (System Informer) */
typedef struct _IDENTITY_ATTRIBUTE
{
    UNICODE_STRING Name;
    USHORT ValueType;
    USHORT Reserved;
    ULONG Flags;
    ULONG ValueCount;
    PVOID Values;
} IDENTITY_ATTRIBUTE;

typedef struct _IDENTITY_ATTRIBUTES
{
    USHORT Version;
    USHORT Reserved;
    ULONG AttributeCount;
    IDENTITY_ATTRIBUTE *Attributes;
} IDENTITY_ATTRIBUTES;

typedef struct _IDENTITY_CHANGE
{
    IDENTITY_ATTRIBUTES *Attributes;
    ULONG *Operations;
} IDENTITY_CHANGE;

#define IDENTITY_REPLACE 4

/* What Windows 11 26100 gives a full trust application; the bits are undocumented, the last ones of the host vary */
#define IDENTITY_PACKAGE_CLAIM 0x400000005ULL
#define IDENTITY_HOST_ID 0x1000000000000004ULL

static
HRESULT
SetIdentity(
    _In_ HANDLE Token,
    _In_ PCWSTR FullName,
    _In_ PCWSTR ApplicationId,
    _In_ PCWSTR Family)
{
    ULONGLONG Claim = IDENTITY_PACKAGE_CLAIM, HostId = IDENTITY_HOST_ID;
    ULONG Operations[] = { IDENTITY_REPLACE, IDENTITY_REPLACE, IDENTITY_REPLACE };
    IDENTITY_ATTRIBUTE List[ARRAYSIZE(Operations)] = { 0 };
    IDENTITY_ATTRIBUTES Attributes = { 1, 0, ARRAYSIZE(List), List };
    IDENTITY_CHANGE Change = { &Attributes, Operations };
    UNICODE_STRING Texts[3];
    NTSTATUS Status;

    RtlInitUnicodeString(&Texts[0], FullName);
    RtlInitUnicodeString(&Texts[1], ApplicationId);
    RtlInitUnicodeString(&Texts[2], Family);

    RtlInitUnicodeString(&List[0].Name, L"WIN://SYSAPPID");
    List[0].ValueType = CLAIM_SECURITY_ATTRIBUTE_TYPE_STRING;
    List[0].ValueCount = ARRAYSIZE(Texts);
    List[0].Values = Texts;
    RtlInitUnicodeString(&List[1].Name, L"WIN://PKG");
    List[1].ValueType = CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64;
    List[1].ValueCount = 1;
    List[1].Values = &Claim;
    RtlInitUnicodeString(&List[2].Name, L"WIN://PKGHOSTID");
    List[2].ValueType = CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64;
    List[2].ValueCount = 1;
    List[2].Values = &HostId;

    Status = NtSetInformationToken(Token, TokenSecurityAttributes, &Change, sizeof(Change));
    return NT_SUCCESS(Status) ? S_OK : HRESULT_FROM_WIN32(RtlNtStatusToDosError(Status));
}

static
HRESULT
FindPackage(
    _In_ HANDLE Token,
    _In_ PCWSTR Family,
    _Out_writes_(APPX_FULL_NAME_SIZE) PWSTR FullName)
{
    WCHAR Sid[APPX_INDEX_NAME_SIZE], Other[APPX_FAMILY_NAME_SIZE];
    HRESULT hr;
    PAPPX_NAME_LIST List;
    ULONG Index;
    LONG Error;

    Error = AppxReadCallerSid(Token, Sid);
    if (Error == ERROR_SUCCESS)
        Error = AppxIndexListUser(Sid, &List);
    if (Error != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(Error);
    hr = HRESULT_FROM_WIN32(ERROR_INSTALL_PACKAGE_NOT_FOUND);
    for (Index = 0; Index < List->Count; Index++)
    {
        if (!AppxNameFamily(List->Names[Index], Other) || _wcsicmp(Family, Other))
            continue;
        hr = StringCchCopyW(FullName, APPX_FULL_NAME_SIZE, List->Names[Index]);
        break;
    }
    AppxIndexFree(List);
    return hr;
}

static
HRESULT
BuildCommand(
    _In_ PCWSTR FullName,
    _In_ PCWSTR ApplicationId,
    _In_opt_ PCWSTR Arguments,
    _Outptr_ PWSTR *Folder,
    _Outptr_ PWSTR *Program,
    _Outptr_ PWSTR *Command)
{
    PWSTR Executable = NULL, EntryPoint = NULL, Slash;
    SIZE_T PathSize, CommandSize;
    HRESULT hr;
    LONG Error;

    *Folder = *Program = *Command = NULL;
    Error = AppxIndexReadApplication(FullName, ApplicationId, APPX_VALUE_ENTRY_POINT, &EntryPoint);
    if (Error == ERROR_FILE_NOT_FOUND)
        return E_APPLICATION_NOT_REGISTERED;
    if (Error == ERROR_SUCCESS)
        Error = AppxIndexReadApplication(FullName, ApplicationId, APPX_VALUE_EXECUTABLE, &Executable);
    if (Error == ERROR_SUCCESS)
        Error = AppxIndexReadString(FullName, APPX_VALUE_PATH, Folder);
    hr = HRESULT_FROM_WIN32(Error);
    if (FAILED(hr))
        goto Done;

    /* TODO: applications of the UWP model, and those that give a uap10:RuntimeBehavior instead of an entry point */
    if (_wcsicmp(EntryPoint, APPX_FULL_TRUST_ENTRY_POINT) || !*Executable)
    {
        hr = HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        goto Done;
    }

    PathSize = wcslen(*Folder) + 1 + wcslen(Executable) + 1;
    CommandSize = PathSize + 3 + (Arguments ? wcslen(Arguments) : 0);
    if (CommandSize > UNICODE_STRING_MAX_CHARS)
    {
        hr = HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
        goto Done;
    }
    *Program = HeapAlloc(GetProcessHeap(), 0, PathSize * sizeof(WCHAR));
    *Command = HeapAlloc(GetProcessHeap(), 0, CommandSize * sizeof(WCHAR));
    if (!*Program || !*Command)
    {
        hr = E_OUTOFMEMORY;
        goto Done;
    }
    hr = StringCchPrintfW(*Program, PathSize, L"%s\\%s", *Folder, Executable);
    assert(SUCCEEDED(hr));
    for (Slash = *Program; (Slash = wcschr(Slash, L'/')); *Slash = L'\\')
        ;
    hr = StringCchPrintfW(*Command, CommandSize, L"\"%s\" %s", *Program, Arguments ? Arguments : L"");
    assert(SUCCEEDED(hr));

Done:
    if (FAILED(hr))
    {
        AppxIndexFree(*Folder);
        AppxIndexFree(*Program);
        AppxIndexFree(*Command);
        *Folder = *Program = *Command = NULL;
    }
    AppxIndexFree(EntryPoint);
    AppxIndexFree(Executable);
    return hr;
}

static
HRESULT
OpenAsCaller(
    _In_ HANDLE Token,
    _In_ PCWSTR Path,
    _In_ DWORD Access,
    _In_ DWORD Flags,
    _Outptr_ HANDLE *File,
    _Out_writes_(APPX_PATH_SIZE) PWSTR RealPath)
{
    HRESULT hr = S_OK;

    if (!SetThreadToken(NULL, Token))
        return LastErrorResult();
    *File = CreateFileW(Path, Access | SYNCHRONIZE, FILE_SHARE_READ, NULL, OPEN_EXISTING, Flags, NULL);
    if (*File == INVALID_HANDLE_VALUE)
        hr = LastErrorResult();
    if (!SetThreadToken(NULL, NULL))
        TerminateProcess(GetCurrentProcess(), GetLastError());
    if (FAILED(hr))
        return hr;

    hr = HRESULT_FROM_WIN32(AppxFinalPath(*File, RealPath));
    /* TODO: network folders; the service would reach them with the account of the computer */
    if (SUCCEEDED(hr) && (RealPath[0] == L'\\' || RealPath[1] != L':'))
        hr = HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    if (FAILED(hr))
        CloseHandle(*File);
    return hr;
}

static
HRESULT
StartProgram(
    _In_ HANDLE Token,
    _In_ PCWSTR Program,
    _In_ PWSTR Command,
    _In_ PVOID Environment,
    _In_ PCWSTR Directory,
    _Out_ DWORD *ProcessId)
{
    WCHAR Desktop[] = L"WinSta0\\Default";
    DWORD Policy = PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_OVERRIDE;
    STARTUPINFOEXW Startup = { { sizeof(Startup) } };
    PROCESS_INFORMATION Process;
    ULONGLONG List[16];
    SIZE_T Size = sizeof(List);
    HRESULT hr = S_OK;

    Startup.StartupInfo.lpDesktop = Desktop;
    Startup.StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
    Startup.StartupInfo.wShowWindow = SW_SHOW;
    Startup.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)List;
    if (!InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &Size))
        return LastErrorResult();
    if (!UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_DESKTOP_APP_POLICY, &Policy,
                                   sizeof(Policy), NULL, NULL) ||
        !CreateProcessAsUserW(Token, Program, Command, NULL, NULL, FALSE,
                              CREATE_UNICODE_ENVIRONMENT | CREATE_DEFAULT_ERROR_MODE | EXTENDED_STARTUPINFO_PRESENT,
                              Environment, Directory, &Startup.StartupInfo, &Process))
    {
        hr = LastErrorResult();
    }
    DeleteProcThreadAttributeList(Startup.lpAttributeList);
    if (FAILED(hr))
        return hr;

    *ProcessId = Process.dwProcessId;
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return S_OK;
}

static
HRESULT
FindProgram(
    _In_ HANDLE CallerToken,
    _In_ PCWSTR Family,
    _In_ PCWSTR ApplicationId,
    _In_opt_ PCWSTR Arguments,
    _Out_writes_(APPX_FULL_NAME_SIZE) PWSTR FullName,
    _Outptr_ PWSTR *Folder,
    _Outptr_ PWSTR *Program,
    _Outptr_ PWSTR *Command)
{
    HRESULT hr = FindPackage(CallerToken, Family, FullName);

    *Folder = *Program = *Command = NULL;
    return FAILED(hr) ? hr : BuildCommand(FullName, ApplicationId, Arguments, Folder, Program, Command);
}

static
HRESULT
OpenProgram(
    _In_ HANDLE CallerToken,
    _In_ PCWSTR PackageFolder,
    _In_ PCWSTR Program,
    _Outptr_ HANDLE *File,
    _Out_writes_(APPX_PATH_SIZE) PWSTR RealProgram,
    _Out_writes_(APPX_PATH_SIZE) PWSTR RealFolder)
{
    HANDLE Folder;
    SIZE_T Length;
    HRESULT hr;

    hr = OpenAsCaller(CallerToken, PackageFolder, FILE_TRAVERSE, FILE_FLAG_BACKUP_SEMANTICS, &Folder, RealFolder);
    if (FAILED(hr))
        return hr;
    CloseHandle(Folder);
    hr = OpenAsCaller(CallerToken, Program, FILE_EXECUTE, 0, File, RealProgram);
    if (FAILED(hr))
        return hr;
    Length = wcslen(RealFolder);
    if (RealFolder[Length - 1] == L'\\')
        Length--;
    if (!_wcsnicmp(RealProgram, RealFolder, Length) && RealProgram[Length] == L'\\')
        return S_OK;
    CloseHandle(*File);
    return E_INVALIDARG;
}

static
HRESULT
SplitApplicationUserModelId(
    _In_ PCWSTR ApplicationUserModelId,
    _Out_writes_(APPX_FAMILY_NAME_SIZE) PWSTR Family,
    _Outptr_ PCWSTR *ApplicationId)
{
    PCWSTR Mark = wcschr(ApplicationUserModelId, L'!');

    if (!Mark || !Mark[1] || FAILED(StringCchCopyNW(Family, APPX_FAMILY_NAME_SIZE, ApplicationUserModelId, Mark - ApplicationUserModelId)))
        return E_INVALIDARG;
    *ApplicationId = Mark + 1;
    return S_OK;
}

static
HRESULT
MakeToken(
    _In_ HANDLE CallerToken,
    _In_ PCWSTR FullName,
    _In_ PCWSTR ApplicationId,
    _Out_ PHANDLE Token)
{
    WCHAR Family[APPX_FAMILY_NAME_SIZE];
    HRESULT hr;

    if (!AppxNameFamily(FullName, Family))
        return E_INVALIDARG;
    if (!DuplicateTokenEx(CallerToken, TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY | TOKEN_ADJUST_DEFAULT |
                          TOKEN_IMPERSONATE, NULL, SecurityImpersonation, TokenPrimary, Token))
    {
        return LastErrorResult();
    }
    hr = SetIdentity(*Token, FullName, ApplicationId, Family);
    if (FAILED(hr))
        CloseHandle(*Token);
    return hr;
}

/* TODO: Windows 11 puts the process in a job of its own and starts it from a DllHost.exe of the user */
static
HRESULT
LaunchOnce(
    _In_ HANDLE CallerToken,
    _In_ PCWSTR ApplicationUserModelId,
    _In_opt_ PCWSTR Arguments,
    _In_ PCWSTR CallerDirectory,
    _Out_ DWORD *ProcessId)
{
    WCHAR Family[APPX_FAMILY_NAME_SIZE], FullName[APPX_FULL_NAME_SIZE], NewName[APPX_FULL_NAME_SIZE], System[MAX_PATH];
    PCWSTR ApplicationId;
    PWSTR PackageFolder, Program, Command, NewFolder, NewProgram, NewCommand, RealProgram, Directory;
    HANDLE Token = NULL, File = NULL, Folder = NULL;
    PVOID Environment = NULL;
    HRESULT hr;

    hr = SplitApplicationUserModelId(ApplicationUserModelId, Family, &ApplicationId);
    if (FAILED(hr))
        return hr;
    AcquireSRWLockShared(&AppxDeploymentLock);
    hr = FindProgram(CallerToken, Family, ApplicationId, Arguments, FullName, &PackageFolder, &Program, &Command);
    ReleaseSRWLockShared(&AppxDeploymentLock);
    if (FAILED(hr))
        return hr;

    /* The caller can make these files slow to open, so no lock is held */
    RealProgram = HeapAlloc(GetProcessHeap(), 0, APPX_PATH_SIZE * sizeof(WCHAR));
    Directory = HeapAlloc(GetProcessHeap(), 0, APPX_PATH_SIZE * sizeof(WCHAR));
    if (!RealProgram || !Directory)
        hr = E_OUTOFMEMORY;
    if (SUCCEEDED(hr))
        hr = OpenProgram(CallerToken, PackageFolder, Program, &File, RealProgram, Directory);
    if (FAILED(hr))
        File = NULL;
    if (SUCCEEDED(hr))
        hr = MakeToken(CallerToken, FullName, ApplicationId, &Token);
    if (FAILED(hr))
        Token = NULL;
    if (SUCCEEDED(hr) && !CreateEnvironmentBlock(&Environment, Token, FALSE))
    {
        Environment = NULL;
        hr = LastErrorResult();
    }
    if (SUCCEEDED(hr) && !GetSystemDirectoryW(System, ARRAYSIZE(System)))
        hr = LastErrorResult();
    if (SUCCEEDED(hr))
    {
        if (CallerDirectory[0] == L'\\' ||
            FAILED(OpenAsCaller(CallerToken, CallerDirectory, FILE_TRAVERSE, FILE_FLAG_BACKUP_SEMANTICS, &Folder, Directory)))
        {
            Folder = NULL;
        }

        AcquireSRWLockShared(&AppxDeploymentLock);
        hr = FindProgram(CallerToken, Family, ApplicationId, Arguments, NewName, &NewFolder, &NewProgram, &NewCommand);
        if (SUCCEEDED(hr) && (_wcsicmp(NewName, FullName) || _wcsicmp(NewProgram, Program)))
            hr = HRESULT_FROM_WIN32(ERROR_RETRY);
        /* CreateProcess takes no longer directory */
        if (SUCCEEDED(hr))
        {
            hr = StartProgram(Token, RealProgram, Command, Environment,
                              Folder && wcslen(Directory) < MAX_PATH - 1 ? Directory : System, ProcessId);
        }
        ReleaseSRWLockShared(&AppxDeploymentLock);
        AppxIndexFree(NewFolder);
        AppxIndexFree(NewProgram);
        AppxIndexFree(NewCommand);
    }

    if (Folder)
        CloseHandle(Folder);
    if (File)
        CloseHandle(File);
    if (Environment)
        DestroyEnvironmentBlock(Environment);
    if (Token)
        CloseHandle(Token);
    AppxIndexFree(Directory);
    AppxIndexFree(RealProgram);
    AppxIndexFree(PackageFolder);
    AppxIndexFree(Program);
    AppxIndexFree(Command);
    return hr;
}

HRESULT
AppxLaunch(
    _In_ HANDLE CallerToken,
    _In_ PCWSTR ApplicationUserModelId,
    _In_opt_ PCWSTR Arguments,
    _In_ PCWSTR CallerDirectory,
    _Out_ DWORD *ProcessId)
{
    ULONG Tries = 3;
    HRESULT hr;

    *ProcessId = 0;
    if (IsTokenRestricted(CallerToken))
        return E_ACCESSDENIED;
    do
        hr = LaunchOnce(CallerToken, ApplicationUserModelId, Arguments, CallerDirectory, ProcessId);
    while (hr == HRESULT_FROM_WIN32(ERROR_RETRY) && --Tries);
    return hr;
}

/* The token is a copy of the one of the caller, with its restrictions, so the caller gains no rights by this */
/* FIXME: the package can be updated or removed before the caller has started the program */
/* TODO: Windows 11 takes the program of any application of the package, not only of the one that is named */
HRESULT
AppxOpenApplicationToken(
    _In_ HANDLE CallerToken,
    _In_ PCWSTR Family,
    _In_ PCWSTR ApplicationUserModelId,
    _In_ PCWSTR Program,
    _Out_ PHANDLE Token)
{
    WCHAR FullName[APPX_FULL_NAME_SIZE], NamedFamily[APPX_FAMILY_NAME_SIZE];
    PWSTR Folder, Expected, Command;
    PCWSTR ApplicationId;
    HRESULT hr;

    *Token = NULL;
    hr = SplitApplicationUserModelId(ApplicationUserModelId, NamedFamily, &ApplicationId);
    if (FAILED(hr))
        return hr;
    if (_wcsicmp(Family, NamedFamily))
        return E_INVALIDARG;

    AcquireSRWLockShared(&AppxDeploymentLock);
    hr = FindProgram(CallerToken, Family, ApplicationId, NULL, FullName, &Folder, &Expected, &Command);
    ReleaseSRWLockShared(&AppxDeploymentLock);
    if (FAILED(hr))
        return hr;
    hr = _wcsicmp(Program, Expected) ? E_INVALIDARG : MakeToken(CallerToken, FullName, ApplicationId, Token);
    AppxIndexFree(Folder);
    AppxIndexFree(Expected);
    AppxIndexFree(Command);
    if (FAILED(hr))
        *Token = NULL;
    return hr;
}
