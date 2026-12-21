/*
 * PROJECT:     LiberNT Service Control Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Find the services that depend on a service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "services.h"

#define NDEBUG
#include <debug.h>

typedef struct _SCM_DEPENDENCY
{
    PSERVICE Service;
    LPWSTR Dependencies;
    BOOL Visited;
} SCM_DEPENDENCY, *PSCM_DEPENDENCY;

static DWORD
ScmReadServiceDependencies(
    _In_ PSERVICE Service,
    _Out_ LPWSTR *Dependencies)
{
    DWORD Size, Type, Error;
    LPWSTR Buffer;
    HKEY ServiceKey;

    *Dependencies = NULL;
    Error = ScmOpenServiceKey(Service->lpServiceName, KEY_READ, &ServiceKey);
    if (Error == ERROR_FILE_NOT_FOUND)
        return ERROR_SUCCESS;
    if (Error != ERROR_SUCCESS)
        return Error;

    do
    {
        Size = 0;
        Error = RegQueryValueExW(ServiceKey, L"DependOnService", NULL, &Type, NULL, &Size);
        if (Error != ERROR_SUCCESS || Type != REG_MULTI_SZ || Size == 0)
            break;
        Buffer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)Size + 3 * sizeof(WCHAR));
        if (Buffer == NULL)
        {
            Error = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }
        Error = RegQueryValueExW(ServiceKey, L"DependOnService", NULL, &Type, (LPBYTE)Buffer, &Size);
        if (Error == ERROR_SUCCESS && Type == REG_MULTI_SZ)
            *Dependencies = Buffer;
        else
            HeapFree(GetProcessHeap(), 0, Buffer);
    } while (Error == ERROR_MORE_DATA);

    RegCloseKey(ServiceKey);
    ASSERT(Error == ERROR_SUCCESS || *Dependencies == NULL);
    return Error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : Error;
}

static BOOL
ScmDependsOn(
    _In_ LPCWSTR Dependencies,
    _In_ LPCWSTR ServiceName)
{
    LPCWSTR Name;

    for (Name = Dependencies; *Name != UNICODE_NULL; Name += wcslen(Name) + 1)
    {
        if (_wcsicmp(Name, ServiceName) == 0)
            return TRUE;
    }
    return FALSE;
}

static VOID
ScmCollectDependents(
    _Inout_updates_(EntryCount) PSCM_DEPENDENCY Entries,
    _In_ DWORD EntryCount,
    _In_ PSERVICE Service,
    _Inout_updates_(EntryCount) PSERVICE *Dependents,
    _Inout_ PDWORD DependentCount)
{
    DWORD i;

    for (i = 0; i < EntryCount; i++)
    {
        if (Entries[i].Visited || Entries[i].Dependencies == NULL)
            continue;
        if (!ScmDependsOn(Entries[i].Dependencies, Service->lpServiceName))
            continue;

        Entries[i].Visited = TRUE;
        ScmCollectDependents(Entries, EntryCount, Entries[i].Service, Dependents, DependentCount);
        ASSERT(*DependentCount < EntryCount);
        Dependents[(*DependentCount)++] = Entries[i].Service;
    }
}

DWORD
ScmGetDependentServices(
    _In_ PSERVICE Service,
    _In_ DWORD ServiceState,
    _Outptr_result_maybenull_ PSERVICE **Services,
    _Out_ PDWORD ServiceCount)
{
    PSCM_DEPENDENCY Entries;
    PSERVICE *Dependents;
    PLIST_ENTRY Entry;
    DWORD Count = 0, Found = 0, Kept = 0, Error = ERROR_SUCCESS, State, i;

    ASSERT(Service != NULL);
    ASSERT(ServiceState != 0);
    ASSERT((ServiceState & ~SERVICE_STATE_ALL) == 0);

    *Services = NULL;
    *ServiceCount = 0;

    for (Entry = ServiceListHead.Flink; Entry != &ServiceListHead; Entry = Entry->Flink)
        Count++;
    ASSERT(Count != 0);

    Entries = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)Count * sizeof(*Entries));
    if (Entries == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    Dependents = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)Count * sizeof(*Dependents));
    if (Dependents == NULL)
    {
        HeapFree(GetProcessHeap(), 0, Entries);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    /* TODO: DependOnGroup is not checked. */
    Entry = ServiceListHead.Blink;
    for (i = 0; i < Count && Error == ERROR_SUCCESS; i++)
    {
        ASSERT(Entry != &ServiceListHead);
        Entries[i].Service = CONTAINING_RECORD(Entry, SERVICE, ServiceListEntry);
        Entries[i].Visited = (Entries[i].Service == Service);
        Error = ScmReadServiceDependencies(Entries[i].Service, &Entries[i].Dependencies);
        Entry = Entry->Blink;
    }

    if (Error == ERROR_SUCCESS)
    {
        ASSERT(Entry == &ServiceListHead);
        ScmCollectDependents(Entries, Count, Service, Dependents, &Found);
        for (i = 0; i < Found; i++)
        {
            State = (Dependents[i]->Status.dwCurrentState == SERVICE_STOPPED) ? SERVICE_INACTIVE : SERVICE_ACTIVE;
            if (ServiceState & State)
                Dependents[Kept++] = Dependents[i];
        }
        ASSERT(Kept <= Found);
        *Services = Dependents;
        *ServiceCount = Kept;
    }
    else
    {
        HeapFree(GetProcessHeap(), 0, Dependents);
    }

    for (i = 0; i < Count; i++)
    {
        if (Entries[i].Dependencies != NULL)
            HeapFree(GetProcessHeap(), 0, Entries[i].Dependencies);
    }
    HeapFree(GetProcessHeap(), 0, Entries);
    return Error;
}
