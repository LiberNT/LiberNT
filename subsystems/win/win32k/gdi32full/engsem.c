/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The semaphores of user-mode printer drivers, critical sections of the process heap
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _ENGINE_EXPORT_
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winddi.h>

HSEMAPHORE
WINAPI
EngCreateSemaphore(VOID)
{
    PRTL_CRITICAL_SECTION Section;

    Section = HeapAlloc(GetProcessHeap(), 0, sizeof(*Section));
    if (Section == NULL)
        return NULL;
    InitializeCriticalSection(Section);
    return (HSEMAPHORE)Section;
}

VOID
WINAPI
EngAcquireSemaphore(
    _Inout_ HSEMAPHORE Semaphore)
{
    EnterCriticalSection((PRTL_CRITICAL_SECTION)Semaphore);
}

VOID
WINAPI
EngReleaseSemaphore(
    _Inout_ HSEMAPHORE Semaphore)
{
    LeaveCriticalSection((PRTL_CRITICAL_SECTION)Semaphore);
}

VOID
WINAPI
EngDeleteSemaphore(
    _In_opt_ HSEMAPHORE Semaphore)
{
    if (Semaphore == NULL)
        return;
    DeleteCriticalSection((PRTL_CRITICAL_SECTION)Semaphore);
    HeapFree(GetProcessHeap(), 0, Semaphore);
}
