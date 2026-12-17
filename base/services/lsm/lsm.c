/*
 * PROJECT:     LiberNT Local Session Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Service that keeps the user and the connection of each session for every build
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "sessionstate.h"
#include <stdio.h>
#include <stdarg.h>

static SERVICE_STATUS_HANDLE StatusHandle;
static SERVICE_STATUS Status;
static HANDLE StopEvent;

typedef ULONG (__cdecl *DEBUG_PRINT)(const char *Format, ...);

static void Log(const char *fmt, ...)
{
    static DEBUG_PRINT DebugPrint;
    char buffer[512];
    va_list args;

    if (!DebugPrint)
        DebugPrint = (DEBUG_PRINT)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "DbgPrint");
    va_start(args, fmt);
    _vsnprintf(buffer, sizeof(buffer) - 1, fmt, args);
    va_end(args);
    buffer[sizeof(buffer) - 1] = 0;
    if (DebugPrint)
        DebugPrint("LSM: %s\n", buffer);
}

BOOL ProcessIsSystem(DWORD id, DWORD session, const WCHAR *image)
{
    BYTE user[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    WCHAR path[MAX_PATH];
    DWORD owner, size;
    const WCHAR *name;
    HANDLE process, token;
    BOOL match = FALSE;

    if (!ProcessIdToSessionId(id, &owner) || owner != session)
        return FALSE;
    process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id);
    if (!process)
        return FALSE;
    if (OpenProcessToken(process, TOKEN_QUERY, &token))
    {
        match = GetTokenInformation(token, TokenUser, user, sizeof(user), &size) &&
                IsWellKnownSid(((TOKEN_USER *)user)->User.Sid, WinLocalSystemSid);
        CloseHandle(token);
    }
    if (match && image)
    {
        size = ARRAYSIZE(path);
        match = QueryFullProcessImageNameW(process, 0, path, &size);
        name = match ? wcsrchr(path, L'\\') : NULL;
        match = name && !_wcsicmp(name + 1, image);
    }
    CloseHandle(process);
    return match;
}

/* Winlogon of a session answers on its remote console pipe, which may appear a few seconds after the session */
DWORD WinlogonCall(DWORD session, REMOTE_CONSOLE_MESSAGE *message)
{
    DWORD mode = PIPE_READMODE_MESSAGE, server, bytes, tries;
    WCHAR name[64];
    HANDLE pipe = INVALID_HANDLE_VALUE;

    _snwprintf(name, ARRAYSIZE(name) - 1, REMOTE_CONSOLE_PIPE_FORMAT, session);
    name[ARRAYSIZE(name) - 1] = 0;
    for (tries = 0; tries < 100 && pipe == INVALID_HANDLE_VALUE; ++tries)
    {
        pipe = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                           SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
        if (pipe == INVALID_HANDLE_VALUE)
            WaitNamedPipeW(name, 100);
    }
    if (pipe == INVALID_HANDLE_VALUE)
    {
        message->Status = GetLastError();
        return message->Status;
    }
    if (!GetNamedPipeServerProcessId(pipe, &server) || !ProcessIsSystem(server, session, L"winlogon.exe") ||
        !SetNamedPipeHandleState(pipe, &mode, NULL, NULL))
        message->Status = ERROR_ACCESS_DENIED;
    else if (!WriteFile(pipe, message, sizeof(*message), &bytes, NULL) ||
             !ReadFile(pipe, message, sizeof(*message), &bytes, NULL) || bytes != sizeof(*message))
        message->Status = ERROR_BROKEN_PIPE;
    CloseHandle(pipe);
    return message->Status;
}

static void SetState(DWORD state, DWORD error)
{
    Status.dwServiceType = SERVICE_WIN32_SHARE_PROCESS;
    Status.dwCurrentState = state;
    Status.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
    Status.dwWin32ExitCode = error;
    Status.dwServiceSpecificExitCode = 0;
    Status.dwCheckPoint = 0;
    Status.dwWaitHint = state == SERVICE_START_PENDING || state == SERVICE_STOP_PENDING ? 10000 : 0;
    SetServiceStatus(StatusHandle, &Status);
}

static DWORD WINAPI Control(DWORD control, DWORD type, void *data, void *context)
{
    switch (control)
    {
        case SERVICE_CONTROL_STOP:
        case SERVICE_CONTROL_SHUTDOWN:
            SetState(SERVICE_STOP_PENDING, NO_ERROR);
            SetEvent(StopEvent);
            return NO_ERROR;
        case SERVICE_CONTROL_INTERROGATE:
            SetServiceStatus(StatusHandle, &Status);
            return NO_ERROR;
        default:
            return ERROR_CALL_NOT_IMPLEMENTED;
    }
}

VOID WINAPI ServiceMain(DWORD argc, LPWSTR *argv)
{
    DWORD error = NO_ERROR;

    StatusHandle = RegisterServiceCtrlHandlerExW(L"LSM", Control, NULL);
    if (!StatusHandle)
        return;
    SetState(SERVICE_START_PENDING, NO_ERROR);
    StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!StopEvent || !SessionStateStart(Log))
    {
        error = GetLastError();
        Log("The session state server did not start: %lu", error);
        if (StopEvent)
            CloseHandle(StopEvent);
        StopEvent = NULL;
        SetState(SERVICE_STOPPED, error ? error : ERROR_SERVICE_SPECIFIC_ERROR);
        return;
    }
    SetState(SERVICE_RUNNING, NO_ERROR);
    WaitForSingleObject(StopEvent, INFINITE);
    SessionStateStop();
    CloseHandle(StopEvent);
    StopEvent = NULL;
    SetState(SERVICE_STOPPED, NO_ERROR);
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    if (reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(instance);
    return TRUE;
}
