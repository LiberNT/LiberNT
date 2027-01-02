/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private declarations of win32kbase.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define _W32KBASE_

#include <ntifs.h>
#include <ndk/exfuncs.h>
#include <ndk/mmfuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/psfuncs.h>
#include <ndk/pstypes.h>
#include <libernt/win32callout.h>
#include <ndk/rtlfuncs.h>
#include <windef.h>
#include <winerror.h>
#include <minwinbase.h>
#undef MAKEINTRESOURCE
#include <wingdi.h>
#include <winuser.h>
#include <ntstrsafe.h>

#include "../include/w32kbase.h"
#include "../include/w32ksession.h"

FORCEINLINE
PVOID
W32kBaseSessionArea(VOID)
{
    PVOID Area = W32GetUserSessionState();

    ASSERT(Area != NULL);
    return Area;
}

#define W32K_BASE_SESSION(Name, Type) W32K_SESSION_PART_OF(W32kBaseSessionArea(), Name, Type)

VOID W32kReleaseThreadLayout(_Inout_ PW32K_THREAD W32Thread);
HKL W32kDefaultLayoutHandleLocked(VOID);
BOOLEAN W32kSetDefaultLayoutLocked(_In_ HKL Handle);
VOID W32kStartThreadLayout(_Inout_ PW32K_THREAD W32Thread);
VOID W32kDCompositionProcessExit(_Inout_ PW32K_PROCESS ProcessInfo);
NTSTATUS W32kReferenceInputSink(_In_ HANDLE SinkHandle, _Outptr_ PVOID *Sink);
HWND W32kInputSinkMouseWindow(_In_ PVOID Object);
VOID W32kInputSinkLuid(_In_ PVOID Object, _Out_ PLUID Luid);

#define W32K_TAG_PROCESS 'pK3W'
#define W32K_TAG_THREAD 'tK3W'
#define W32K_TAG_HANDLES 'hK3W'
#define W32K_TAG_USER 'uK3W'
#define W32K_TAG_GDI 'gK3W'
#define W32K_TAG_NAME 'nK3W'
#define W32K_TAG_WINSTA_USER 'sK3W'
#define W32K_TAG_SECURITY 'aK3W'

#define W32K_USER_HANDLE_LIMIT 0x10000UL
#define W32K_GDI_HANDLE_LIMIT 0x10000UL

VOID W32kInitializeRegions(VOID);

struct _W32K_WINSTA
{
    ULONG SessionId;
    ULONG Flags;
    LIST_ENTRY Desktops;
    UNICODE_STRING Name;
    PVOID FullState;
    LUID UserLuid;
    PSID UserSid;
    ULONG UserSidLength;
    HANDLE LockProcessId;
};

#define W32K_WINSTA_INTERACTIVE 0x00000001UL
#define W32K_WINSTA_NOIO 0x00000002UL
#define W32K_WINSTA_LOCKED 0x00000004UL

#define W32K_MAX_DESKTOPS 0x10000UL

typedef struct _W32K_DESKTOP_VIEW
{
    LIST_ENTRY Link;
    PW32K_DESKTOP Desktop;
    PVOID ClientBase;
} W32K_DESKTOP_VIEW, *PW32K_DESKTOP_VIEW;

typedef struct _W32K_SESSION
{
    ULONG SessionId;
    ERESOURCE UserLock;
    PVOID AtomTable;
    PEPROCESS CsrProcess;
    PW32K_WINSTA InteractiveWindowStation;
    PW32K_DESKTOP InputDesktop;
    LIST_ENTRY Desktops;
    HANDLE WindowStationsDirectory;
    PKEVENT PowerRequestEvent;
    PKEVENT MediaChangeEvent;
    FAST_MUTEX PowerRequestLock;
    LIST_ENTRY PowerRequests;
    ULONG DisplayState;
} W32K_SESSION, *PW32K_SESSION;

PW32K_SESSION W32kCurrentSession(VOID);
#define W32kSession (*W32kCurrentSession())
extern W32K_FULL_CALLBACKS W32kFullCallbacks;

FORCEINLINE
BOOLEAN
W32kIsHandleValue(
    _In_opt_ HANDLE Handle)
{
    ULONG_PTR Value = (ULONG_PTR)Handle;

    return (ULONG_PTR)(ULONG)Value == Value || (ULONG_PTR)(LONG_PTR)(LONG)(ULONG)Value == Value;
}

NTSTATUS W32kInitializeUserHandles(VOID);
VOID W32kFreeDesktopHandles(_Inout_ PW32K_PROCESS W32Process);
NTSTATUS W32kPowerEventCallout(_Inout_ PW32_POWER_EVENT_CALLOUT Parameters);
VOID W32kSetPowerRequestEvent(_In_opt_ PKEVENT Event);
VOID W32kReportConsoleInput(VOID);
NTSTATUS W32kInitializeGdiHandles(VOID);
VOID W32kCountDisplayChange(VOID);
PLONG W32kMapAdapterCounter(VOID);
NTSTATUS W32kEngInitialize(VOID);
BOOLEAN W32kSessionHasDisplayDevices(VOID);
NTSTATUS W32kStartDisplayDevices(VOID);
NTSTATUS W32kInitializeDisplayDevices(_In_ PDRIVER_OBJECT DriverObject);
VOID W32kDestroyProcessUserObjects(_In_ PVOID Owner);
VOID W32kReleaseProcessPhysicalMonitors(_In_ HANDLE ProcessId);
NTSTATUS NTAPI W32kJobCallout(_In_ PW32_JOB_CALLOUT Parameters);
BOOLEAN W32kIsUserObjectAccessible(_In_ HANDLE Handle, _In_opt_ PEPROCESS OwnerProcess, _In_ BOOLEAN Secure);
BOOLEAN W32kHasJobRestrictions(_In_ PEPROCESS Process);
NTKERNELAPI NTSTATUS NTAPI PsAcquireProcessExitSynchronization(_In_ PEPROCESS Process);
NTKERNELAPI VOID NTAPI PsReleaseProcessExitSynchronization(_In_ PEPROCESS Process);

VOID W32kLinkSessionProcess(_Inout_ PW32K_PROCESS W32Process);
PW32K_PROCESS W32kNextSessionProcess(_In_opt_ PW32K_PROCESS W32Process);
VOID W32kPublishThreadFlags(_In_ PW32K_THREAD W32Thread);
VOID W32kDestroyProcessGdiObjects(_In_ HANDLE ProcessId);
NTSTATUS W32kMapGdiSharedMemory(_In_ PEPROCESS Process);
NTSTATUS W32kMapUserSharedMemory(_In_ PEPROCESS Process, _Out_ PVOID *ClientView);
NTSTATUS W32kInitializeDesktopHeaps(VOID);
NTSTATUS W32kCreateDesktopHeap(_Inout_ PW32K_DESKTOP Desktop);
VOID W32kDestroyDesktopHeap(_Inout_ PW32K_DESKTOP Desktop);
NTSTATUS W32kMapDesktopView(_Inout_ PW32K_PROCESS W32Process, _In_ PW32K_DESKTOP Desktop, _Out_ PVOID *ClientBase);
VOID W32kUnmapDesktopViews(_Inout_ PW32K_PROCESS W32Process);
VOID W32kUnmapViewsOfDesktop(_In_ PW32K_DESKTOP Desktop);
VOID W32kRetireDesktop(_Inout_ PW32K_DESKTOP Desktop);
VOID W32kPublishClientInfo(_In_ PW32K_THREAD W32Thread);
NTSTATUS W32kConnectThreadDesktop(_Inout_ PW32K_THREAD W32Thread);
PW32K_USER_SYSTEM_INFO W32kGetSharedSystemInfo(VOID);
VOID W32kPublishSystemInfo(VOID);
VOID W32kFitCursorToScreen(VOID);
ULONG W32kGetSystemDpi(VOID);
VOID W32kEndCursorClip(VOID);
VOID W32kLoadSystemDpi(VOID);
ULONG W32kReadUserObjectQuota(_In_ ULONG Default, _In_ ULONG Minimum, _In_ ULONG Maximum);
NTSTATUS W32kCreateMonitors(VOID);
#define W32K_SCALE_NAME_CHARS 80
VOID W32kLoadMonitorScales(_In_ BOOLEAN DefaultUser);
LONG W32kLoadMonitorScale(_In_ BOOLEAN DefaultUser, _In_ PCWSTR Monitor);
BOOLEAN W32kSaveMonitorScale(_In_ PCWSTR Monitor, _In_ LONG Step);
ULONG W32kGetMonitorCountLocked(VOID);
VOID W32kMovePointToMonitorLocked(_Inout_ PPOINT Point);
BOOLEAN NTAPI W32kGetWindowDisplayName(_In_ HWND Window, _Out_writes_(Count) PWCHAR Device, _In_ ULONG Count);
BOOLEAN W32kGetPrimaryMonitorLocked(_Out_ PRECT Monitor, _Out_ PRECT Work);
BOOLEAN W32kSetMonitorWorkAreaLocked(_In_ const RECT *Work);
VOID W32kPublishMonitorsLocked(_Inout_ PW32K_USER_SYSTEM_INFO System);
NTKERNELAPI PPEB NTAPI PsGetProcessPeb(_In_ PEPROCESS Process);

NTSTATUS NTAPI W32kProcessCallout(_In_ PEPROCESS Process, _In_ BOOLEAN Create);
NTSTATUS NTAPI W32kThreadCallout(_In_ PETHREAD Thread, _In_ ULONG Event);
PVOID NTAPI W32kGlobalAtomTableCallout(VOID);

NTSTATUS NTAPI W32kWindowStationOkToClose(_In_ PW32_OBJECT_OK_TO_CLOSE_CALLOUT Parameters);
NTSTATUS NTAPI W32kWindowStationClose(_In_ PW32_OBJECT_CLOSE_CALLOUT Parameters);
NTSTATUS NTAPI W32kWindowStationDelete(_In_ PW32_OBJECT_DELETE_CALLOUT Parameters);
NTSTATUS NTAPI W32kWindowStationParse(_In_ PW32_OBJECT_PARSE_CALLOUT Parameters);
NTSTATUS NTAPI W32kWindowStationOpen(_In_ PW32_OBJECT_OPEN_CALLOUT Parameters);
NTSTATUS NTAPI W32kDesktopOpen(_In_ PW32_OBJECT_OPEN_CALLOUT Parameters);
NTSTATUS NTAPI W32kDesktopOkToClose(_In_ PW32_OBJECT_OK_TO_CLOSE_CALLOUT Parameters);
NTSTATUS NTAPI W32kDesktopClose(_In_ PW32_OBJECT_CLOSE_CALLOUT Parameters);
NTSTATUS NTAPI W32kDesktopDelete(_In_ PW32_OBJECT_DELETE_CALLOUT Parameters);

BOOLEAN W32kDeleteEngineObject(_In_ HANDLE Handle, _In_ W32K_GDI_TYPE Type);

FORCEINLINE
BOOLEAN
W32kIsGdiType(
    _In_ ULONG Type)
{
    switch (Type)
    {
        case W32kGdiTypeDc:
        case W32kGdiTypeRegion:
        case W32kGdiTypeSurface:
        case W32kGdiTypePalette:
        case W32kGdiTypeColorSpace:
        case W32kGdiTypeFont:
        case W32kGdiTypeBrush:
        case W32kGdiTypeEnhMetaDc:
        case W32kGdiTypeMetafile:
        case W32kGdiTypePen:
        case W32kGdiTypeEnhMetafile:
        case W32kGdiTypeExtPen:
        case W32kGdiTypeMetaDc:
            return TRUE;
        default:
            return FALSE;
    }
}
