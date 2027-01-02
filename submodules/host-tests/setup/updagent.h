/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The update agent on a system the test answers for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#include <hostcrt.h>
#include "base/setup/libernt/updagent.c"
#include <hostkernel32.h>

#define RESPONSE ((HANDLE)(ULONG_PTR)4)
#define PACKAGE ((HANDLE)(ULONG_PTR)5)
#define IMAGE ((HANDLE)(ULONG_PTR)6)

static char Response[1024];
static WCHAR RequestedUrl[1024];
static ULONG StagedTagId, Requests, Writes, Position;
static BYTE PackageHash, ImageContent, Hashed;
static BOOL StageExists;

static HRESULT WINAPI JobAddFile(IBackgroundCopyJob *Job, LPCWSTR Url, LPCWSTR Path) { wcscpy(RequestedUrl, Url); return S_OK; }
static HRESULT WINAPI JobSetNoProgressTimeout(IBackgroundCopyJob *Job, ULONG Seconds) { return S_OK; }
static HRESULT WINAPI JobResume(IBackgroundCopyJob *Job) { ++Requests; return S_OK; }
static HRESULT WINAPI JobGetState(IBackgroundCopyJob *Job, BG_JOB_STATE *State) { *State = BG_JOB_STATE_TRANSFERRED; return S_OK; }
static HRESULT WINAPI JobGetProgress(IBackgroundCopyJob *Job, BG_JOB_PROGRESS *Progress) { return E_FAIL; }
static HRESULT WINAPI JobComplete(IBackgroundCopyJob *Job) { return S_OK; }
static ULONG WINAPI JobRelease(IBackgroundCopyJob *Job) { return 0; }

static IBackgroundCopyJobVtbl JobMethods =
{
    .Release = JobRelease, .AddFile = JobAddFile, .Resume = JobResume, .Complete = JobComplete,
    .GetState = JobGetState, .GetProgress = JobGetProgress, .SetNoProgressTimeout = JobSetNoProgressTimeout,
};
static IBackgroundCopyJob Job = { &JobMethods };

static HRESULT WINAPI
ManagerCreateJob(IBackgroundCopyManager *Manager, LPCWSTR Name, BG_JOB_TYPE Type, GUID *Id, IBackgroundCopyJob **Result)
{
    *Result = &Job;
    return S_OK;
}

static ULONG WINAPI ManagerRelease(IBackgroundCopyManager *Manager) { return 0; }
static IBackgroundCopyManagerVtbl ManagerMethods = { .Release = ManagerRelease, .CreateJob = ManagerCreateJob };
static IBackgroundCopyManager Manager = { &ManagerMethods };

HRESULT WINAPI
CoCreateInstance(REFCLSID Class, LPUNKNOWN Outer, DWORD Context, REFIID Interface, LPVOID *Object)
{
    *Object = &Manager;
    return S_OK;
}

ULONG __cdecl DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...) { return 0; }
DWORD WINAPI GetTickCount(VOID) { return 0; }
VOID WINAPI GetSystemTimeAsFileTime(LPFILETIME Time) { ZeroMemory(Time, sizeof(*Time)); }
VOID WINAPI GetNativeSystemInfo(LPSYSTEM_INFO Info) { Info->wProcessorArchitecture = PROCESSOR_ARCHITECTURE_ARM64; }
DWORD WINAPI GetTempPathW(DWORD Length, LPWSTR Path) { wcscpy(Path, L"C:\\Temp\\"); return 8; }
UINT WINAPI GetSystemDirectoryW(LPWSTR Path, UINT Length) { wcscpy(Path, L"C:\\Windows\\system32"); return 19; }

HANDLE WINAPI
CreateFileW(LPCWSTR Path, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition, DWORD Flags, HANDLE Template)
{
    Position = 0;
    return wcsstr(Path, L".json") ? RESPONSE : wcsstr(Path, L".zip") ? PACKAGE : IMAGE;
}

DWORD WINAPI GetFileSize(HANDLE File, LPDWORD High) { return (DWORD)strlen(Response); }

BOOL WINAPI
ReadFile(HANDLE File, LPVOID Buffer, DWORD Size, LPDWORD Read, LPOVERLAPPED Overlapped)
{
    *Read = Position ? 0 : File == RESPONSE ? Size : 1;
    if (File == RESPONSE)
        memcpy(Buffer, Response, *Read);
    else if (*Read)
        *(BYTE *)Buffer = File == PACKAGE ? PackageHash : ImageContent;
    Position += *Read;
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
BOOL WINAPI DeleteFileW(LPCWSTR Path) { return TRUE; }
DWORD WINAPI GetFileAttributesW(LPCWSTR Path) { return StageExists ? FILE_ATTRIBUTE_NORMAL : INVALID_FILE_ATTRIBUTES; }
BOOL IsStageDirectoryTrusted(PCWSTR Path) { return TRUE; }

UINT WINAPI
GetPrivateProfileIntW(LPCWSTR Section, LPCWSTR Key, INT Default, LPCWSTR File)
{
    return wcscmp(Key, L"TagId") ? Default : StagedTagId;
}

DWORD WINAPI
GetPrivateProfileStringW(LPCWSTR Section, LPCWSTR Key, LPCWSTR Default, LPWSTR Value, DWORD Length, LPCWSTR File)
{
    wcscpy(Value, L"id");
    return 2;
}

LONG WINAPI
RegGetValueW(HKEY Key, LPCWSTR Path, LPCWSTR Name, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    return ERROR_FILE_NOT_FOUND;
}

LONG WINAPI
RegCreateKeyExW(HKEY Key, LPCWSTR Name, DWORD Reserved, LPWSTR Class, DWORD Options, REGSAM Access,
                LPSECURITY_ATTRIBUTES Security, PHKEY Result, LPDWORD Disposition)
{
    *Result = (HKEY)(ULONG_PTR)7;
    return ERROR_SUCCESS;
}

LONG WINAPI
RegSetValueExW(HKEY Key, LPCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size)
{
    ++Writes;
    return ERROR_SUCCESS;
}

LONG WINAPI RegDeleteValueW(HKEY Key, LPCWSTR Name) { return ERROR_SUCCESS; }
LONG WINAPI RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }
