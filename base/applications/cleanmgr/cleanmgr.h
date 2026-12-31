/*
 * PROJECT:     LiberNT Disk Cleanup
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Declarations shared by the files of the program
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdarg.h>

#define COBJMACROS
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <wingdi.h>
#include <winnls.h>
#include <winuser.h>
#include <commctrl.h>
#include <prsht.h>
#include <objbase.h>
#include <oaidl.h>
#include <oleauto.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <strsafe.h>
#include <emptyvc.h>

#include "resource.h"

#define NO_PROFILE ((ULONG)-1)

typedef struct _HANDLER
{
    WCHAR KeyName[256];
    HKEY Key;
    IEmptyVolumeCache *Cache;
    PWSTR Name;
    PWSTR Description;
    PWSTR Button;
    HICON Icon;
    DWORD Flags;
    DWORD Priority;
    ULONGLONG Size;
    BOOL Selected;
    BOOL Purged;
} HANDLER, *PHANDLER;

typedef struct _CLEANUP
{
    WCHAR Root[4];
    WCHAR DriveName[MAX_PATH];
    DWORD Mode;
    ULONG Profile;
    BOOL UpgradeOnly;
    PHANDLER Handlers;
    ULONG Count;
    HWND Window;
    LONG Cancelled;
    BOOL Accepted;
    ULONGLONG Total;
    ULONGLONG Done;
} CLEANUP, *PCLEANUP;

/* Sent to CLEANUP.Window: the name of the handler at work, the progress in thousandths, the end */
#define WM_CLEANUP_HANDLER  (WM_APP + 1)
#define WM_CLEANUP_PROGRESS (WM_APP + 2)
#define WM_CLEANUP_DONE     (WM_APP + 3)

typedef VOID (*PCLEANUP_ROUTINE)(PCLEANUP Cleanup, PVOID Context);

extern HINSTANCE Instance;

/* handlers.c */
BOOL StartHandlerThread(VOID);
VOID StopHandlerThread(VOID);
BOOL QueueToHandlers(PCLEANUP_ROUTINE Routine, PCLEANUP Cleanup, PVOID Context);
VOID LoadHandlers(PCLEANUP Cleanup, PVOID Context);
VOID PurgeHandlers(PCLEANUP Cleanup, PVOID Context);
VOID ShowHandlerFiles(PCLEANUP Cleanup, PVOID Context);
VOID UnloadHandlers(PCLEANUP Cleanup, PVOID Context);
VOID SignalDone(PCLEANUP Cleanup, PVOID Context);
VOID SaveSelection(PCLEANUP Cleanup);

/* window.c */
PWSTR FormatResource(UINT Id, ...);
BOOL RunWithProgress(PCLEANUP Cleanup, HWND Parent, UINT Dialog, PCLEANUP_ROUTINE Routine);
BOOL ShowCleanupSheet(PCLEANUP Cleanup);
BOOL SelectDrive(PWCHAR Root);
VOID ShowBadDrive(PCWSTR Root);
VOID ShowUsage(VOID);
VOID GetDriveName(PCWSTR Root, PWSTR Name, UINT Size, HICON *Icon);
BOOL IsElevated(VOID);
