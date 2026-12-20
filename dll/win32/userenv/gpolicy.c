/*
 * PROJECT:     LiberNT User Environment
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Group Policy notifications, refresh and critical sections
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define NDEBUG
#include <debug.h>

typedef struct _GP_NOTIFICATION
{
    struct _GP_NOTIFICATION *Next;
    HANDLE Event;
    BOOL Machine;
} GP_NOTIFICATION, *PGP_NOTIFICATION;

typedef struct _GP_SECTION
{
    HANDLE Mutex;
    HANDLE Entered;
    HANDLE Leave;
    HANDLE Owner;
    DWORD Wait;
} GP_SECTION, *PGP_SECTION;

static CRITICAL_SECTION NotificationLock;
static PGP_NOTIFICATION Notifications;

VOID
InitializeGPNotifications(VOID)
{
    InitializeCriticalSection(&NotificationLock);
    Notifications = NULL;
}

VOID
UninitializeGPNotifications(VOID)
{
    PGP_NOTIFICATION Notification;

    EnterCriticalSection(&NotificationLock);
    while (Notifications != NULL)
    {
        Notification = Notifications;
        Notifications = Notification->Next;
        LocalFree(Notification);
    }
    LeaveCriticalSection(&NotificationLock);
    DeleteCriticalSection(&NotificationLock);
}

BOOL
WINAPI
RegisterGPNotification(
    _In_ HANDLE hEvent,
    _In_ BOOL bMachine)
{
    PGP_NOTIFICATION Notification;

    Notification = LocalAlloc(LMEM_FIXED, sizeof(*Notification));
    if (Notification == NULL)
        return FALSE;
    Notification->Event = hEvent;
    Notification->Machine = bMachine;

    /* TODO: signal the registered events when the Group Policy service applies a policy */
    EnterCriticalSection(&NotificationLock);
    Notification->Next = Notifications;
    Notifications = Notification;
    LeaveCriticalSection(&NotificationLock);
    return TRUE;
}

BOOL
WINAPI
UnregisterGPNotification(
    _In_ HANDLE hEvent)
{
    PGP_NOTIFICATION Notification = NULL, *Link;

    EnterCriticalSection(&NotificationLock);
    for (Link = &Notifications; *Link != NULL; Link = &(*Link)->Next)
    {
        if ((*Link)->Event == hEvent)
        {
            Notification = *Link;
            *Link = Notification->Next;
            break;
        }
    }
    LeaveCriticalSection(&NotificationLock);

    if (Notification == NULL)
        return FALSE;
    LocalFree(Notification);
    return TRUE;
}

BOOL
WINAPI
RefreshPolicy(
    _In_ BOOL bMachine)
{
    /* TODO: ask the Group Policy service to apply the policy now */
    return TRUE;
}

BOOL
WINAPI
RefreshPolicyEx(
    _In_ BOOL bMachine,
    _In_ DWORD dwOptions)
{
    if (dwOptions & ~RP_FORCE)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return RefreshPolicy(bMachine);
}

static
DWORD
WINAPI
CriticalPolicySectionOwner(
    _In_ LPVOID Parameter)
{
    PGP_SECTION Section = Parameter;
    DWORD Wait;

    ASSERT(Section->Mutex != NULL);
    ASSERT(Section->Entered != NULL);
    ASSERT(Section->Leave != NULL);
    Wait = WaitForSingleObject(Section->Mutex, 600000);
    Section->Wait = Wait;
    SetEvent(Section->Entered);
    if (Wait != WAIT_OBJECT_0 && Wait != WAIT_ABANDONED)
        return 0;

    WaitForSingleObject(Section->Leave, INFINITE);
    ReleaseMutex(Section->Mutex);
    return 0;
}

static
VOID
FreeCriticalPolicySection(
    _In_ PGP_SECTION Section)
{
    if (Section->Owner != NULL)
    {
        SetEvent(Section->Leave);
        WaitForSingleObject(Section->Owner, INFINITE);
        CloseHandle(Section->Owner);
    }
    if (Section->Leave != NULL)
        CloseHandle(Section->Leave);
    if (Section->Entered != NULL)
        CloseHandle(Section->Entered);
    if (Section->Mutex != NULL)
        CloseHandle(Section->Mutex);
    LocalFree(Section);
}

/* TODO: the Group Policy service holds the section; an owner thread per entry stands in for it */
HANDLE
WINAPI
EnterCriticalPolicySection(
    _In_ BOOL bMachine)
{
    SECURITY_ATTRIBUTES Attributes;
    PSECURITY_DESCRIPTOR Descriptor;
    PGP_SECTION Section;
    DWORD Error;

    Section = LocalAlloc(LPTR, sizeof(*Section));
    if (Section == NULL)
        return NULL;

    Descriptor = CreateDefaultSecurityDescriptor();
    if (Descriptor != NULL)
    {
        Attributes.nLength = sizeof(Attributes);
        Attributes.lpSecurityDescriptor = Descriptor;
        Attributes.bInheritHandle = FALSE;
        Section->Mutex = CreateMutexW(&Attributes, FALSE,
                                      bMachine ? L"Global\\userenv: machine policy mutex"
                                               : L"userenv: user policy mutex");
        LocalFree(Descriptor);
    }
    if (Section->Mutex != NULL)
        Section->Entered = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (Section->Entered != NULL)
        Section->Leave = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Section->Leave != NULL)
        Section->Owner = CreateThread(NULL, 0, CriticalPolicySectionOwner, Section, 0, NULL);
    if (Section->Owner != NULL && WaitForSingleObject(Section->Entered, INFINITE) == WAIT_OBJECT_0 &&
        Section->Wait != WAIT_FAILED)
    {
        return (HANDLE)Section;
    }

    Error = GetLastError();
    FreeCriticalPolicySection(Section);
    SetLastError(Error);
    return NULL;
}

BOOL
WINAPI
LeaveCriticalPolicySection(
    _In_ HANDLE hSection)
{
    if (hSection == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    FreeCriticalPolicySection((PGP_SECTION)hSection);
    return TRUE;
}

static
BOOL
WaitForForegroundProcessing(
    _In_ PCWSTR EventName)
{
    HANDLE Event;
    BOOL Result;

    /* TODO: the Group Policy service signals the end of its foreground processing */
    Event = OpenEventW(SYNCHRONIZE, FALSE, EventName);
    if (Event == NULL)
        return FALSE;
    Result = WaitForSingleObject(Event, INFINITE) != WAIT_FAILED;
    CloseHandle(Event);
    return Result;
}

BOOL
WINAPI
WaitForUserPolicyForegroundProcessing(VOID)
{
    return WaitForForegroundProcessing(L"userenv: User Policy Foreground Done Event");
}

BOOL
WINAPI
WaitForMachinePolicyForegroundProcessing(VOID)
{
    return WaitForForegroundProcessing(L"Global\\userenv: Machine Policy Foreground Done Event");
}

DWORD
WINAPI
GetAppliedGPOListA(
    _In_ DWORD dwFlags,
    _In_ LPCSTR pMachineName,
    _In_ PSID pSidUser,
    _In_ GUID *pGuidExtension,
    _Out_ PGROUP_POLICY_OBJECTA *ppGPOList)
{
    /* TODO: the list of the policy objects applied by the Group Policy service */
    return ERROR_CALL_NOT_IMPLEMENTED;
}

DWORD
WINAPI
GetAppliedGPOListW(
    _In_ DWORD dwFlags,
    _In_ LPCWSTR pMachineName,
    _In_ PSID pSidUser,
    _In_ GUID *pGuidExtension,
    _Out_ PGROUP_POLICY_OBJECTW *ppGPOList)
{
    /* TODO: the list of the policy objects applied by the Group Policy service */
    return ERROR_CALL_NOT_IMPLEMENTED;
}
