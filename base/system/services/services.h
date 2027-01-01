/*
 * services.h
 */

#ifndef _SERVICES_H
#define _SERVICES_H

#include <stdio.h>
#include <stdlib.h>

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H

#include <windef.h>
#include <winbase.h>
#include <winsvc.h>
#include <winreg.h>
#include <winuser.h>
#include <netevent.h>

#define NTOS_MODE_USER
#include <ndk/setypes.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>

#include <services/services.h>
#include <svcctl_s.h>

#include "resource.h"

#define SERVICE_START_WAIT_HINT 2000

typedef struct _SERVICE_GROUP
{
    LIST_ENTRY GroupListEntry;
    LPWSTR lpGroupName;

    DWORD dwRefCount;
    BOOLEAN ServicesRunning;
    ULONG TagCount;
    PULONG TagArray;

    WCHAR szGroupName[1];
} SERVICE_GROUP, *PSERVICE_GROUP;


typedef struct _SERVICE_IMAGE
{
    LIST_ENTRY ImageListEntry;
    LPWSTR pszImagePath;
    LPWSTR pszAccountName;
    DWORD dwImageRunCount;

    HANDLE hControlPipe;
    HANDLE hProcess;
    DWORD dwProcessId;
    HANDLE hToken;
    HANDLE hProfile;
    ULONG ImageSerial;
    BOOL bSharedProcess;
    BOOL bProcessWatched;
    BOOL bStopping;
    BOOL bConnecting;
    DWORD dwConnectError;
} SERVICE_IMAGE, *PSERVICE_IMAGE;


typedef struct _SERVICE
{
    LIST_ENTRY ServiceListEntry;
    LPWSTR lpServiceName;
    LPWSTR lpDisplayName;
    PSERVICE_GROUP lpGroup;
    PSERVICE_IMAGE lpImage;
    BOOL bDeleted;
    BOOL bStartInProgress;
    DWORD dwResumeCount;
    LONG RefCount;

    SERVICE_STATUS Status;
    DWORD dwStartType;
    DWORD dwServiceSidType;
    DWORD dwErrorControl;
    DWORD dwTag;

    DWORD dwServiceBits;
    DWORD dwServiceTag;
    DWORD dwFailureCount;
    ULONGLONG ullLastFailureTime;

    ULONG Flags;

    PSECURITY_DESCRIPTOR pSecurityDescriptor;

    BOOLEAN ServiceVisited;

    LIST_ENTRY HandleListHead;
    DWORD dwStartReason;

    WCHAR szServiceName[1];
} SERVICE, *PSERVICE;


#define LOCK_TAG 0x4C697041 /* 'ApiL' */

typedef struct _SERVICE_FAILURE_ACTIONS_VALUE
{
    DWORD dwResetPeriod;
    DWORD lpRebootMsg;
    DWORD lpCommand;
    DWORD cActions;
    DWORD lpsaActions;
} SERVICE_FAILURE_ACTIONS_VALUE, *PSERVICE_FAILURE_ACTIONS_VALUE;

typedef struct _START_LOCK
{
    DWORD Tag;             /* Must be LOCK_TAG */
    DWORD TimeWhenLocked;  /* Number of seconds since 1970 */
    WCHAR LockOwner[ANYSIZE_ARRAY];
} START_LOCK, *PSTART_LOCK;


/* VARIABLES ***************************************************************/

extern LIST_ENTRY ServiceListHead;
extern LIST_ENTRY GroupListHead;
extern LIST_ENTRY ImageListHead;
extern BOOL ScmInitialize;
extern BOOL ScmShutdown;
extern BOOL ScmLiveSetup;
extern BOOL ScmSetupInProgress;
extern PSECURITY_DESCRIPTOR pPipeSD;


/* FUNCTIONS ***************************************************************/

/* config.c */

DWORD ScmOpenServiceKey(LPWSTR lpServiceName,
                        REGSAM samDesired,
                        PHKEY phKey);

DWORD ScmCreateServiceKey(LPCWSTR lpServiceName,
                          REGSAM samDesired,
                          PHKEY phKey);

DWORD ScmWriteDependencies(HKEY hServiceKey,
                           LPCWSTR lpDependencies,
                           DWORD dwDependenciesLength);

DWORD ScmMarkServiceForDelete(PSERVICE pService);
BOOL ScmIsDeleteFlagSet(HKEY hServiceKey);

DWORD ScmReadString(HKEY hServiceKey,
                    LPCWSTR lpValueName,
                    LPWSTR *lpValue);

DWORD
ScmReadDependencies(HKEY hServiceKey,
                    LPWSTR *lpDependencies,
                    DWORD *lpdwDependenciesLength);

DWORD
ScmSetServicePassword(
    _In_ PCWSTR pszServiceName,
    _In_ PCWSTR pszPassword);

DWORD
ScmWriteSecurityDescriptor(
    _In_ HKEY hServiceKey,
    _In_ PSECURITY_DESCRIPTOR pSecurityDescriptor);

DWORD
ScmReadSecurityDescriptor(
    _In_ HKEY hServiceKey,
    _Out_ PSECURITY_DESCRIPTOR *ppSecurityDescriptor);

DWORD
ScmDeleteRegKey(
    _In_ HKEY hKey,
    _In_ PCWSTR pszSubKey);

DWORD
ScmDecryptPassword(
    _In_ PVOID ContextHandle,
    _In_ PBYTE pPassword,
    _In_ DWORD dwPasswordSize,
    _Out_ PWSTR *pDecryptedPassword);


/* bootconfig.c */

VOID
ScmReadBootConfigPolicy(VOID);

DWORD
ScmAcceptBoot(VOID);

DWORD
ScmRunLastKnownGood(VOID);


/* database.c */

DWORD ScmCreateServiceDatabase(VOID);
VOID ScmShutdownServiceDatabase(VOID);
VOID ScmGetBootAndSystemDriverState(VOID);
VOID ScmAutoStartServices(VOID);
VOID ScmScheduleDelayedAutoStart(VOID);
DWORD
ScmGetDependentServices(
    _In_ PSERVICE Service,
    _In_ DWORD ServiceState,
    _Outptr_result_maybenull_ PSERVICE **Services,
    _Out_ PDWORD ServiceCount);

DWORD
ScmPackDependentServices(
    _In_reads_(Count) PSERVICE *Services,
    _In_ DWORD Count,
    _Out_writes_bytes_opt_(BufferSize) LPBYTE Buffer,
    _In_ DWORD BufferSize,
    _In_ BOOL Unicode,
    _Inout_ LPDWORD BytesNeeded,
    _Inout_ LPDWORD Returned);
BOOL
ScmReadDelayedAutoStart(
    _In_ HKEY ServiceKey);
DWORD
ScmSetDelayedAutoStart(
    _In_ HKEY ServiceKey,
    _In_opt_ const SERVICE_DELAYED_AUTO_START_INFO *Info);
DWORD
ScmQueryDelayedAutoStart(
    _In_ HKEY ServiceKey,
    _Out_writes_bytes_opt_(BufferSize) LPBYTE Buffer,
    _In_ DWORD BufferSize,
    _Out_ LPDWORD BytesNeeded);
VOID ScmLoadSystemProfile(VOID);
VOID ScmAutoShutdownServices(VOID);
DWORD ScmStartService(PSERVICE Service,
                      DWORD argc,
                      const PCWSTR* argv);

DWORD ScmWaitForDependency(PSERVICE Dependency);
DWORD ScmReferenceService(PSERVICE lpService);
DWORD ScmDereferenceService(PSERVICE lpService);

VOID ScmRemoveServiceImage(PSERVICE_IMAGE pServiceImage);
DWORD ScmRunServiceCommand(PSERVICE pService, LPWSTR lpCommandLine);
BOOL ScmImageHasServices(PSERVICE_IMAGE pServiceImage);
PSERVICE ScmGetServiceEntryByName(LPCWSTR lpServiceName);
PSERVICE ScmGetServiceEntryByDisplayName(LPCWSTR lpDisplayName);
PSERVICE ScmGetServiceEntryByResumeCount(DWORD dwResumeCount);
PSERVICE ScmGetServiceEntryByStatusHandle(DWORD hServiceStatus);
DWORD ScmCreateNewServiceRecord(LPCWSTR lpServiceName,
                                PSERVICE *lpServiceRecord,
                                DWORD dwServiceType,
                                DWORD dwStartType);
VOID ScmDeleteServiceRecord(PSERVICE lpService);
DWORD ScmMarkServiceForDelete(PSERVICE pService);

DWORD
ScmSendControlPacket(
    _In_ HANDLE hControlPipe,
    _In_ PCWSTR pServiceName,
    _In_ DWORD dwControl,
    _In_ DWORD dwControlpacketSize,
    _In_ PVOID pControlPacket);

DWORD
ScmControlServiceEx(
    _In_ HANDLE hControlPipe,
    _In_ PCWSTR pServiceName,
    _In_ DWORD dwControl,
    _In_ DWORD hServiceStatus,
    _In_opt_ DWORD dwServiceTag,
    _In_ DWORD dwStartReason,
    _In_opt_ DWORD argc,
    _In_reads_opt_(argc) const PCWSTR* argv);

DWORD
ScmControlService(
    _In_ HANDLE hControlPipe,
    _In_ PCWSTR pServiceName,
    _In_ DWORD dwControl,
    _In_ DWORD hServiceStatus);

BOOL ScmLockDatabaseExclusive(VOID);
BOOL ScmLockDatabaseShared(VOID);
VOID ScmUnlockDatabase(VOID);

VOID ScmInitNamedPipeCriticalSection(VOID);
VOID ScmDeleteNamedPipeCriticalSection(VOID);

DWORD ScmGetServiceNameFromTag(PTAG_INFO_NAME_FROM_TAG_IN_PARAMS InParams,
                               PTAG_INFO_NAME_FROM_TAG_OUT_PARAMS *OutParams);

DWORD ScmGenerateServiceTag(PSERVICE lpServiceRecord);

/* drvctl.c */

DWORD ScmStartDriver(PSERVICE lpService);
DWORD ScmControlDriver(PSERVICE lpService,
                       DWORD dwControl,
                       LPSERVICE_STATUS lpServiceStatus);


/* failure.c */

VOID ScmServiceFailure(PSERVICE lpService, BOOL bCrashed);


/* trigger.c */

DWORD ScmSetServiceTriggers(HKEY hServiceKey, const SERVICE_TRIGGER_INFO *lpInfo);
DWORD ScmQueryServiceTriggers(HKEY hServiceKey, LPBYTE lpBuffer, DWORD cbBufSize, LPDWORD pcbBytesNeeded);
VOID ScmStartTriggers(VOID);
VOID ScmTriggersChanged(VOID);


/* groupdb.c */

PSERVICE_GROUP
ScmGetServiceGroupByName(
    _In_ LPCWSTR lpGroupName);

DWORD ScmCreateGroupList(VOID);
DWORD ScmSetServiceGroup(PSERVICE lpService,
                         LPCWSTR lpGroupName);


/* lock.c */

DWORD ScmAcquireServiceStartLock(IN BOOL IsServiceController,
                                 OUT LPSC_RPC_LOCK lpLock);
DWORD ScmReleaseServiceStartLock(IN OUT LPSC_RPC_LOCK lpLock);
DWORD ScmQueryServiceLockStatusW(OUT LPQUERY_SERVICE_LOCK_STATUSW lpLockStatus,
                                 IN DWORD cbBufSize,
                                 OUT LPDWORD pcbBytesNeeded);
DWORD ScmQueryServiceLockStatusA(OUT LPQUERY_SERVICE_LOCK_STATUSA lpLockStatus,
                                 IN DWORD cbBufSize,
                                 OUT LPDWORD pcbBytesNeeded);


/* rpcserver.c */

VOID ScmStartRpcServer(VOID);
VOID ScmInitServiceNotify(VOID);
VOID ScmNotifyServiceStatus(PSERVICE lpService);
VOID ScmNotifyServiceDatabase(LPCWSTR lpServiceName, DWORD dwEvent);
extern CRITICAL_SECTION ScmStatusChangeLock;
extern CONDITION_VARIABLE ScmStatusChanged;
DWORD ScmReadFailureActions(HKEY hServiceKey,
                            PSERVICE_FAILURE_ACTIONS_VALUE *lpValue,
                            LPDWORD lpActionCount);


/* security.c */

DWORD ScmInitializeSecurity(VOID);
VOID ScmShutdownSecurity(VOID);

DWORD
ScmCreateDefaultServiceSD(
    PSECURITY_DESCRIPTOR *ppSecurityDescriptor);


/* objsecurity.c */

DWORD ScmLoadManagerDescriptor(VOID);
DWORD ScmCopyManagerDescriptor(_Out_ PSECURITY_DESCRIPTOR *Descriptor);


/* services.c */

VOID PrintString(LPCSTR fmt, ...);
DWORD SetSecurityServicesEvent(VOID);
VOID ScmLogEvent(DWORD dwEventId,
                 WORD wType,
                 WORD wStrings,
                 LPCWSTR *lpStrings);
VOID ScmWaitForLsa(VOID);

#endif /* _SERVICES_H */
