/*
 * PROJECT:     LiberNT Task Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Restarting Windows Explorer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline BOOL TmGetExplorerPath(WCHAR* path, UINT cch)
{
    static const WCHAR name[] = L"\\explorer.exe";
    UINT len = GetWindowsDirectoryW(path, cch);

    if (!len || len + ARRAYSIZE(name) > cch)
        return FALSE;
    lstrcpyW(path + len, name);
    return TRUE;
}

static inline BOOL TmIsExplorerProcess(DWORD pid)
{
    WCHAR explorer[MAX_PATH], image[MAX_PATH];
    DWORD size = ARRAYSIZE(image), session, ownSession;
    HANDLE process;
    BOOL result;

    if (!ProcessIdToSessionId(pid, &session) || !ProcessIdToSessionId(GetCurrentProcessId(), &ownSession) ||
        session != ownSession || !TmGetExplorerPath(explorer, ARRAYSIZE(explorer)))
    {
        return FALSE;
    }

    process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return FALSE;
    result = QueryFullProcessImageNameW(process, 0, image, &size) && !lstrcmpiW(image, explorer);
    CloseHandle(process);
    return result;
}

static inline BOOL TmIsShellProcess(DWORD pid)
{
    DWORD owner = 0;
    HWND shell = GetShellWindow();

    return shell && GetWindowThreadProcessId(shell, &owner) && owner == pid;
}

static inline BOOL TmIsAutoRestartShellEnabled(void)
{
    DWORD value = 1;
    DWORD size = sizeof(value);

    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon",
                     L"AutoRestartShell", RRF_RT_REG_DWORD, NULL, &value, &size) != ERROR_SUCCESS)
    {
        return TRUE;
    }
    return value != 0;
}

/* Creates a suspended Explorer with the token of another one, which may not be elevated like the caller */
static inline BOOL TmCreateExplorerLike(HANDLE process, PROCESS_INFORMATION* info)
{
    WCHAR explorer[MAX_PATH];
    STARTUPINFOW startup = { sizeof(startup) };
    HANDLE token, copy;
    DWORD error;
    BOOL result;

    if (!TmGetExplorerPath(explorer, ARRAYSIZE(explorer)) ||
        !OpenProcessToken(process, TOKEN_QUERY | TOKEN_DUPLICATE, &token))
    {
        return FALSE;
    }
    result = DuplicateTokenEx(token, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &copy);
    error = GetLastError();
    CloseHandle(token);
    if (!result)
    {
        SetLastError(error);
        return FALSE;
    }

    result = CreateProcessWithTokenW(copy, 0, explorer, NULL, CREATE_SUSPENDED, NULL, NULL, &startup, info);
    error = GetLastError();
    CloseHandle(copy);
    /* A caller without the privilege is not elevated either, so its own token will do */
    if (!result && error == ERROR_PRIVILEGE_NOT_HELD)
        return CreateProcessW(explorer, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &startup, info);
    SetLastError(error);
    return result;
}

static inline BOOL TmRestartExplorer(DWORD pid)
{
    PROCESS_INFORMATION info;
    HANDLE process = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
    BOOL result = FALSE;

    if (!process)
        return FALSE;
    if (!TmIsExplorerProcess(pid))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
    }
    else if (TmIsShellProcess(pid) && TmIsAutoRestartShellEnabled())
    {
        /* Winlogon starts the shell again unless its exit code is 1 */
        result = TerminateProcess(process, 0);
    }
    else if (TmCreateExplorerLike(process, &info))
    {
        /* The new process becomes the shell only once the old one is gone */
        result = TerminateProcess(process, 0);
        if (result)
        {
            WaitForSingleObject(process, 5000);
            ResumeThread(info.hThread);
        }
        else
        {
            TerminateProcess(info.hProcess, 0);
        }
        CloseHandle(info.hThread);
        CloseHandle(info.hProcess);
    }
    CloseHandle(process);
    return result;
}
