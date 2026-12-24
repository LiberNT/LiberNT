/*
 * PROJECT:     LiberNT Audio Services
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Audio service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "audioservice.h"

#include <stdio.h>
#include <sddl.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#include <libernt/audioenginehost.h>

#define NDEBUG
#include <debug.h>

#define MAX_ENGINE_HOSTS 32
/* Read and write the pipe and set its read mode, but never create an instance of it */
#define ENGINE_HOST_CLIENT_SDDL L"D:(A;;0x12019b;;;WD)(A;;0x12019b;;;RC)(A;;GA;;;SY)(A;;GA;;;LS)S:(ML;;NW;;;LW)"

typedef struct _ENGINE_HOST
{
    DWORD SessionId;
    DWORD EndpointIndex;
    HANDLE Process;
} ENGINE_HOST;

const WCHAR AudioServiceName[] = L"Audiosrv";

static ENGINE_HOST EngineHosts[MAX_ENGINE_HOSTS];
static HANDLE EngineHostThread;
static HANDLE EngineHostStopEvent;
static LONG EngineHostSerial;

static VOID
ReapEngineHosts(VOID)
{
    ULONG Index;

    for (Index = 0; Index < MAX_ENGINE_HOSTS; Index++)
    {
        if (EngineHosts[Index].Process && WaitForSingleObject(EngineHosts[Index].Process, 0) != WAIT_TIMEOUT)
        {
            CloseHandle(EngineHosts[Index].Process);
            ZeroMemory(&EngineHosts[Index], sizeof(EngineHosts[Index]));
        }
    }
}

static HRESULT
StartEngineHost(DWORD SessionId, const AUDIO_ENGINE_HOST_REQUEST *Request)
{
    WCHAR CommandLine[MAX_PATH + 64 + sizeof(*Request) * 2], ReadyName[64], SystemDirectory[MAX_PATH], *Hex;
    PROCESS_INFORMATION ProcessInfo;
    STARTUPINFOW StartupInfo;
    HANDLE Ready, Waits[2];
    ENGINE_HOST *Free = NULL;
    DWORD Wait, ExitCode;
    ULONG Index;
    HRESULT hr;

    ReapEngineHosts();
    for (Index = 0; Index < MAX_ENGINE_HOSTS; Index++)
    {
        if (!EngineHosts[Index].Process)
        {
            if (!Free)
                Free = &EngineHosts[Index];
            continue;
        }
        if (EngineHosts[Index].SessionId == SessionId && EngineHosts[Index].EndpointIndex == Request->EndpointIndex)
            return S_OK;
    }
    if (!Free)
        return E_OUTOFMEMORY;

    if (!GetSystemDirectoryW(SystemDirectory, ARRAYSIZE(SystemDirectory)))
        return HRESULT_FROM_WIN32(GetLastError());
    swprintf(ReadyName, ARRAYSIZE(ReadyName), L"LiberNT.AudioEngineHost.%lu.%ld", GetCurrentProcessId(),
             InterlockedIncrement(&EngineHostSerial));
    Ready = CreateEventW(NULL, TRUE, FALSE, ReadyName);
    if (!Ready)
    {
        DPRINT1("Cannot create %S: %lu\n", ReadyName, GetLastError());
        return HRESULT_FROM_WIN32(GetLastError());
    }

    swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\\audiodg.exe\" %lu %s ", SystemDirectory, SessionId, ReadyName);
    Hex = CommandLine + wcslen(CommandLine);
    for (Index = 0; Index < sizeof(*Request); Index++)
        swprintf(Hex + Index * 2, 3, L"%02x", ((const BYTE *)Request)[Index]);

    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, SystemDirectory, &StartupInfo,
                        &ProcessInfo))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        DPRINT1("Cannot start %S: %lu\n", CommandLine, GetLastError());
        CloseHandle(Ready);
        return hr;
    }
    CloseHandle(ProcessInfo.hThread);

    Waits[0] = Ready;
    Waits[1] = ProcessInfo.hProcess;
    Wait = WaitForMultipleObjects(ARRAYSIZE(Waits), Waits, FALSE, AUDIO_ENGINE_HOST_WAIT_MS);
    CloseHandle(Ready);
    if (Wait == WAIT_OBJECT_0 + 1)
    {
        /* S_FALSE: another program already plays the endpoint */
        hr = GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode) ? (HRESULT)ExitCode : HRESULT_FROM_WIN32(GetLastError());
        CloseHandle(ProcessInfo.hProcess);
        if (FAILED(hr))
            DPRINT1("%S ended with 0x%08lx\n", CommandLine, hr);
        return SUCCEEDED(hr) ? S_OK : hr;
    }

    Free->SessionId = SessionId;
    Free->EndpointIndex = Request->EndpointIndex;
    Free->Process = ProcessInfo.hProcess;
    return Wait == WAIT_OBJECT_0 ? S_OK : HRESULT_FROM_WIN32(ERROR_TIMEOUT);
}

static BOOL
CompletePipeIo(HANDLE Pipe, OVERLAPPED *Overlapped, BOOL Done, DWORD Timeout, DWORD *Transferred)
{
    HANDLE Waits[2] = { EngineHostStopEvent, Overlapped->hEvent };

    if (!Done && GetLastError() != ERROR_IO_PENDING)
        return FALSE;
    if (WaitForMultipleObjects(ARRAYSIZE(Waits), Waits, FALSE, Timeout) != WAIT_OBJECT_0 + 1)
    {
        CancelIo(Pipe);
        GetOverlappedResult(Pipe, Overlapped, Transferred, TRUE);
        return FALSE;
    }
    return GetOverlappedResult(Pipe, Overlapped, Transferred, FALSE);
}

static VOID
ServeEngineHostRequest(HANDLE Pipe, OVERLAPPED *Overlapped)
{
    AUDIO_ENGINE_HOST_REQUEST Request;
    AUDIO_ENGINE_HOST_REPLY Reply;
    ULONG SessionId, ProcessId;
    DWORD Transferred = 0;

    if (!CompletePipeIo(Pipe, Overlapped, ReadFile(Pipe, &Request, sizeof(Request), NULL, Overlapped),
                        AUDIO_ENGINE_HOST_WAIT_MS, &Transferred) ||
        Transferred != sizeof(Request))
        return;

    if (!GetNamedPipeClientSessionId(Pipe, &SessionId) &&
        (!GetNamedPipeClientProcessId(Pipe, &ProcessId) || !ProcessIdToSessionId(ProcessId, &SessionId)))
        Reply.Status = HRESULT_FROM_WIN32(GetLastError());
    else if (Request.Version != AUDIO_ENGINE_HOST_VERSION)
        Reply.Status = E_INVALIDARG;
    else
        Reply.Status = StartEngineHost(SessionId, &Request);
    if (FAILED(Reply.Status))
        DPRINT1("Cannot play endpoint %lu for session %lu: 0x%08lx\n", Request.EndpointIndex, SessionId, Reply.Status);

    CompletePipeIo(Pipe, Overlapped, WriteFile(Pipe, &Reply, sizeof(Reply), NULL, Overlapped), AUDIO_ENGINE_HOST_WAIT_MS,
                   &Transferred);
}

static DWORD WINAPI
EngineHostServer(PVOID Context)
{
    SECURITY_ATTRIBUTES *Security = Context;
    DWORD Flags = PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE, Transferred;
    OVERLAPPED Overlapped;
    BOOL Connected;
    HANDLE Pipe;

    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    while (Overlapped.hEvent && WaitForSingleObject(EngineHostStopEvent, 0) == WAIT_TIMEOUT)
    {
        Pipe = CreateNamedPipeW(AUDIO_ENGINE_HOST_PIPE_NAME, Flags,
                                PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1,
                                sizeof(AUDIO_ENGINE_HOST_REPLY), sizeof(AUDIO_ENGINE_HOST_REQUEST), 0, Security);
        if (Pipe == INVALID_HANDLE_VALUE)
            break;
        Flags &= ~FILE_FLAG_FIRST_PIPE_INSTANCE;

        Connected = ConnectNamedPipe(Pipe, &Overlapped);
        if (!Connected && GetLastError() == ERROR_PIPE_CONNECTED)
            Connected = TRUE;
        else
            Connected = CompletePipeIo(Pipe, &Overlapped, Connected, INFINITE, &Transferred);
        if (Connected)
            ServeEngineHostRequest(Pipe, &Overlapped);
        DisconnectNamedPipe(Pipe);
        CloseHandle(Pipe);
    }

    if (Overlapped.hEvent)
        CloseHandle(Overlapped.hEvent);
    LocalFree(Security->lpSecurityDescriptor);
    HeapFree(GetProcessHeap(), 0, Security);
    return 0;
}

DWORD
AudioServiceStart(VOID)
{
    SECURITY_ATTRIBUTES *Security;
    DWORD Error;

    EngineHostStopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!EngineHostStopEvent)
        return GetLastError();
    Security = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Security));
    if (!Security)
    {
        CloseHandle(EngineHostStopEvent);
        EngineHostStopEvent = NULL;
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    Security->nLength = sizeof(*Security);
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(ENGINE_HOST_CLIENT_SDDL, SDDL_REVISION_1,
                                                              &Security->lpSecurityDescriptor, NULL))
    {
        Error = GetLastError();
        HeapFree(GetProcessHeap(), 0, Security);
        CloseHandle(EngineHostStopEvent);
        EngineHostStopEvent = NULL;
        return Error;
    }

    EngineHostThread = CreateThread(NULL, 0, EngineHostServer, Security, 0, NULL);
    if (!EngineHostThread)
    {
        Error = GetLastError();
        LocalFree(Security->lpSecurityDescriptor);
        HeapFree(GetProcessHeap(), 0, Security);
        CloseHandle(EngineHostStopEvent);
        EngineHostStopEvent = NULL;
        return Error;
    }
    return NO_ERROR;
}

VOID
AudioServiceUpdate(VOID)
{
}

VOID
AudioServiceStop(VOID)
{
    ULONG Index;

    SetEvent(EngineHostStopEvent);
    WaitForSingleObject(EngineHostThread, INFINITE);
    CloseHandle(EngineHostThread);
    EngineHostThread = NULL;
    CloseHandle(EngineHostStopEvent);
    EngineHostStopEvent = NULL;

    /* The hosts end once their programs have stopped playing */
    for (Index = 0; Index < MAX_ENGINE_HOSTS; Index++)
    {
        if (EngineHosts[Index].Process)
            CloseHandle(EngineHosts[Index].Process);
        ZeroMemory(&EngineHosts[Index], sizeof(EngineHosts[Index]));
    }
}
