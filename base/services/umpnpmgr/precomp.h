/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * FILE:             base/services/umpnpmgr/install.c
 * PURPOSE:          Device installer
 * PROGRAMMER:       Eric Kohl (eric.kohl@reactos.org)
 *                   Hervé Poussineau (hpoussin@reactos.org)
 *                   Colin Finck (colin@reactos.org)
 */

#ifndef _UMPNPMGR_PCH_
#define _UMPNPMGR_PCH_

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winsvc.h>
#include <winuser.h>
#include <dbt.h>
#include <stdio.h>
#include <cmfuncs.h>
#include <rtlfuncs.h>
#include <setypes.h>
#include <sddl.h>
#include <umpnpmgr/sysguid.h>
#include <umpnpmgr/pnpsetup.h>
#include <wdmguid.h>
#include <cfgmgr32.h>
#include <regstr.h>
#include <userenv.h>
#include <shlwapi.h>
#include <winsvc_undoc.h>
#include <pnp_s.h>
#include <pnpsw_s.h>
#include <plugplay_s.h>
#include <dll/newdevp.h>


#define LOGCONF_NAME_BUFFER_SIZE 32

typedef struct
{
    LIST_ENTRY ListEntry;
    BOOL Arrival;
    WCHAR DeviceIds[ANYSIZE_ARRAY];
} DeviceInstallParams;

typedef enum
{
    CLASS_NOTIFICATION = 1,
    TARGET_NOTIFICATION
} NOTIFICATION_TYPE;


typedef struct
{
    LIST_ENTRY ListEntry;
    NOTIFICATION_TYPE dwType;
    PWSTR pszName;
    DWORD_PTR hRecipient;
    DWORD ulFlags;
    GUID ClassGuid;
} NOTIFY_ENTRY, *PNOTIFY_ENTRY;

/* disable.c */

CONFIGRET
EnableDeviceInstance(
    _In_ PWSTR DeviceId);


/* event.c */

DWORD
WINAPI
PnpEventThread(
    LPVOID lpParameter);


/* listener.c */

VOID
InitializeListeners(VOID);

VOID
BroadcastListenerEvent(
    _In_ DWORD Code,
    _In_ PCWSTR Path,
    _In_reads_bytes_(Size) const BYTE *Data,
    _In_ UINT Size);

BOOL
GetPhysicalDeviceObjectName(
    _In_ PCWSTR DeviceInstance,
    _Out_writes_bytes_(BufferSize) PWSTR Buffer,
    _In_ ULONG BufferSize);

BOOL
QueryListeners(
    _In_ DWORD Code,
    _In_ PCWSTR Path,
    _In_reads_bytes_(Size) const BYTE *Data,
    _In_ UINT Size);


/* install.c */

extern HANDLE hUserToken;
extern HANDLE hInstallEvent;
extern HANDLE hNoPendingInstalls;
extern HANDLE hBootInstallComplete;

/* Device-install event list */
extern HANDLE hDeviceInstallListMutex;
extern LIST_ENTRY DeviceInstallListHead;
extern HANDLE hDeviceInstallListNotEmpty;
extern LIST_ENTRY DoNotInstallListHead;

VOID
SetDeviceDoNotInstall(
    _In_ PCWSTR DeviceId,
    _In_ BOOL DoNotInstall);

BOOL
IsDeviceDoNotInstall(
    _In_ PCWSTR DeviceId);

BOOL
QueueDeviceInstall(
    _In_ PCWSTR DeviceId);

BOOL
SetupIsActive(VOID);

DWORD
WINAPI
DeviceInstallThread(
    LPVOID lpParameter);


/* rpcserver.c */

extern LIST_ENTRY NotificationListHead;
extern RTL_RESOURCE NotificationListLock;

DWORD
WINAPI
RpcServerThread(
    LPVOID lpParameter);

CONFIGRET
WINAPI
NtStatusToCrError(
    _In_ NTSTATUS Status);

CONFIGRET
GetDeviceStatus(
    _In_ LPWSTR pszDeviceID,
    _Out_ DWORD *pulStatus,
    _Out_ DWORD *pulProblem);

CONFIGRET
SetDeviceStatus(
    _In_ LPWSTR pszDeviceID,
    _In_ DWORD ulStatus,
    _In_ DWORD ulProblem);

CONFIGRET
ClearDeviceStatus(
    _In_ LPWSTR pszDeviceID,
    _In_ DWORD ulStatus,
    _In_ DWORD ulProblem);

CONFIGRET
DisableDeviceInstance(
    _In_ LPWSTR pszDeviceInstance,
    _Inout_opt_ PPNP_VETO_TYPE pVetoType,
    _Inout_opt_ LPWSTR pszVetoName,
    _In_ DWORD ulNameLength);

BOOL
IsValidDeviceInstanceID(
    _In_ PWSTR pszDeviceInstanceID);

BOOL
IsRootDeviceInstanceID(
    _In_ PWSTR pszDeviceInstanceID);

BOOL
IsPresentDeviceInstanceID(
    _In_ LPWSTR pszDeviceInstanceID);


/* umpnpmgr.c */

extern HKEY hEnumKey;
extern HKEY hClassKey;
extern BOOL g_ShuttingDown;
extern BOOL g_IsMiniNT;

CONFIGRET
CheckDeviceEjectable(
    _In_ PCWSTR DeviceId,
    _Out_opt_ PPNP_VETO_TYPE VetoType,
    _Out_writes_opt_(NameLength) PWSTR VetoName,
    _In_ ULONG NameLength);

#endif /* _UMPNPMGR_PCH_ */
