/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the process and thread creation routines of a driver are told
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define IOCTL_PSNOTIFY_PROCESS        1
#define IOCTL_PSNOTIFY_THREAD         2
#define IOCTL_PSNOTIFY_REFUSE         3
#define IOCTL_PSNOTIFY_SYSTEM_THREAD  4

#define PSNOTIFY_TEXT 128

typedef struct _PSNOTIFY_PROCESS
{
    ULONG ProcessId;
    ULONG Creations;
    ULONG Exits;
    ULONG ParentProcessId;
    ULONG CreatingProcessId;
    ULONG CreatingThreadId;
    ULONG CurrentProcessId;
    ULONG CurrentThreadId;
    ULONG Irql;
    ULONG NormalApcsDisabled;
    ULONG HasFileObject;
    ULONG FileOpenNameAvailable;
    LONG CreationStatus;
    WCHAR ImageFileName[PSNOTIFY_TEXT];
    WCHAR CommandLine[PSNOTIFY_TEXT];
} PSNOTIFY_PROCESS, *PPSNOTIFY_PROCESS;

typedef struct _PSNOTIFY_THREAD
{
    ULONG ThreadId;
    ULONG Creations;
    ULONG CurrentProcessId;
    ULONG CurrentThreadId;
    ULONG NonSystemCreations;
    ULONG NonSystemCurrentProcessId;
    ULONG NonSystemCurrentThreadId;
    ULONG SubsystemsCreations;
    ULONG SubsystemsCurrentProcessId;
    ULONG SubsystemsCurrentThreadId;
} PSNOTIFY_THREAD, *PPSNOTIFY_THREAD;
