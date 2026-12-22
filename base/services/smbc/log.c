/*
 * PROJECT:     LiberNT SMB2/3 client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The engine's log: a file with a size limit, and the one before it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "smbc.h"
#include <stdarg.h>
#include <stdio.h>
#include <assert.h>

#define SMBC_LOG_LIMIT (1024 * 1024)

static SRWLOCK g_LogLock = SRWLOCK_INIT;
static WCHAR g_LogPath[MAX_PATH], g_LogOldPath[MAX_PATH];
static HANDLE g_LogFile = INVALID_HANDLE_VALUE;
static ULONG g_LogSize;

static VOID
SmbcLogCreate(DWORD Disposition)
{
    LARGE_INTEGER Size;

    g_LogSize = 0;
    g_LogFile = CreateFileW(g_LogPath, FILE_APPEND_DATA | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL,
                            Disposition, FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_LogFile != INVALID_HANDLE_VALUE && GetFileSizeEx(g_LogFile, &Size))
        g_LogSize = Size.QuadPart > SMBC_LOG_LIMIT ? SMBC_LOG_LIMIT : Size.LowPart;
}

VOID
SmbcLogOpen(VOID)
{
    WCHAR Folder[MAX_PATH];
    UINT Length = GetSystemDirectoryW(Folder, ARRAYSIZE(Folder));

    if (Length == 0 || Length + sizeof("\\smbc.old.log") > ARRAYSIZE(Folder))
        return;
    AcquireSRWLockExclusive(&g_LogLock);
    assert(g_LogFile == INVALID_HANDLE_VALUE);
    lstrcpyW(g_LogPath, Folder);
    lstrcatW(g_LogPath, L"\\smbc.log");
    lstrcpyW(g_LogOldPath, Folder);
    lstrcatW(g_LogOldPath, L"\\smbc.old.log");
    SmbcLogCreate(OPEN_ALWAYS);
    ReleaseSRWLockExclusive(&g_LogLock);
}

VOID
SmbcLogClose(VOID)
{
    AcquireSRWLockExclusive(&g_LogLock);
    if (g_LogFile != INVALID_HANDLE_VALUE)
        CloseHandle(g_LogFile);
    g_LogFile = INVALID_HANDLE_VALUE;
    ReleaseSRWLockExclusive(&g_LogLock);
}

VOID
SmbcLog(const char *Format, ...)
{
    char Text[600];
    va_list Args;
    int Start, Length;
    DWORD Written;

    Start = _snprintf(Text, sizeof(Text), "%lu ", (ULONG)GetTickCount());
    va_start(Args, Format);
    Length = _vsnprintf(Text + Start, sizeof(Text) - Start, Format, Args);
    va_end(Args);
    if (Length < 0 || Length >= (int)sizeof(Text) - Start)
    {
        Length = sizeof(Text) - Start - 1;
        Text[sizeof(Text) - 2] = '\n';
        Text[sizeof(Text) - 1] = 0;
    }
    OutputDebugStringA(Text + Start);
    Length += Start;

    AcquireSRWLockExclusive(&g_LogLock);
    if (g_LogFile != INVALID_HANDLE_VALUE && g_LogSize + Length > SMBC_LOG_LIMIT)
    {
        CloseHandle(g_LogFile);
        MoveFileExW(g_LogPath, g_LogOldPath, MOVEFILE_REPLACE_EXISTING);
        SmbcLogCreate(CREATE_ALWAYS);
    }
    if (g_LogFile != INVALID_HANDLE_VALUE && WriteFile(g_LogFile, Text, Length, &Written, NULL))
        g_LogSize += Written;
    ReleaseSRWLockExclusive(&g_LogLock);
}
