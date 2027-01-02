/*
 * PROJECT:     LiberNT Task Scheduler service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Identify callers and decide which tasks they can use
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _TASK_CALLER
{
    HANDLE Token;
    BOOL Administrator;
    DWORD SessionId;
    union
    {
        TOKEN_USER TokenUser;
        BYTE Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    } User;
} TASK_CALLER;

HRESULT TaskAccessGetCaller(TASK_CALLER *Caller);
void TaskAccessFreeCaller(TASK_CALLER *Caller);
BOOL TaskAccessIsAdministrator(void);
BOOL TaskAccessIsPlainPath(const WCHAR *Path);
HRESULT TaskAccessCheckFile(const TASK_CALLER *Caller, const WCHAR *Name, DWORD Access);
HRESULT TaskAccessCheckPath(const WCHAR *Path, const WCHAR *Name, DWORD Access);
HRESULT TaskAccessCreateFile(const WCHAR *Name, HANDLE *File);
HRESULT TaskAccessOpenFile(const TASK_CALLER *Caller, const WCHAR *Name, DWORD Access, HANDLE *File);
HRESULT TaskAccessGrantHandle(const TASK_CALLER *Caller, HANDLE File);
HRESULT TaskAccessGrantFile(const TASK_CALLER *Caller, const WCHAR *Name);
