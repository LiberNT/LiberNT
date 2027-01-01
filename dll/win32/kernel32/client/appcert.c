/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The DLLs that decide whether a program may start
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include "include/process.h"

#define NDEBUG
#include <debug.h>

/* The reasons a certification DLL is called for */
#define APPCERT_IMAGE_OK_TO_RUN 1
#define APPCERT_CREATION_ALLOWED 2
#define APPCERT_CREATION_DENIED 3

#define APPCERT_NOT_LOADED 0
#define APPCERT_LOADING 1
#define APPCERT_LOADED 2

typedef NTSTATUS (NTAPI *PCREATE_PROCESS_NOTIFY)(LPCWSTR ApplicationName, ULONG Reason);

typedef struct _BASEP_APPCERT_DLL
{
    LIST_ENTRY Entry;
    PCREATE_PROCESS_NOTIFY Notify;
} BASEP_APPCERT_DLL, *PBASEP_APPCERT_DLL;

LIST_ENTRY BasepAppCertDllsList;
RTL_CRITICAL_SECTION gcsAppCert;
static LONG BasepAppCertState = APPCERT_NOT_LOADED;

static
NTSTATUS
NTAPI
BasepLoadAppCertDll(
    _In_ PWSTR ValueName,
    _In_ ULONG ValueType,
    _In_ PVOID ValueData,
    _In_ ULONG ValueLength,
    _In_ PVOID Context,
    _In_ PVOID EntryContext)
{
    PBASEP_APPCERT_DLL Dll;
    PCREATE_PROCESS_NOTIFY Notify;
    HMODULE Module;
    PWSTR Name;

    UNREFERENCED_PARAMETER(ValueName);
    UNREFERENCED_PARAMETER(ValueType);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(EntryContext);

    Name = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)ValueLength + 2 * sizeof(WCHAR));
    if (!Name)
        return STATUS_NO_MEMORY;
    RtlCopyMemory(Name, ValueData, ValueLength);
    Module = *Name ? LoadLibraryW(Name) : NULL;
    RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
    if (!Module)
        return STATUS_SUCCESS;

    Notify = (PCREATE_PROCESS_NOTIFY)GetProcAddress(Module, "CreateProcessNotify");
    Dll = Notify ? RtlAllocateHeap(RtlGetProcessHeap(), 0, sizeof(*Dll)) : NULL;
    if (!Dll)
    {
        FreeLibrary(Module);
        return Notify ? STATUS_NO_MEMORY : STATUS_SUCCESS;
    }
    Dll->Notify = Notify;
    InsertTailList(&BasepAppCertDllsList, &Dll->Entry);
    return STATUS_SUCCESS;
}

/* A DLL that starts a process while it is loaded comes back here on the same thread and finds the ones before it */
static
NTSTATUS
BasepLoadAppCertDlls(VOID)
{
    RTL_QUERY_REGISTRY_TABLE Table[2] = { { 0 } };
    NTSTATUS Status = STATUS_SUCCESS;

    if (ReadAcquire(&BasepAppCertState) == APPCERT_LOADED)
        return STATUS_SUCCESS;

    RtlEnterCriticalSection(&gcsAppCert);
    if (BasepAppCertState == APPCERT_NOT_LOADED)
    {
        ASSERT(IsListEmpty(&BasepAppCertDllsList));
        BasepAppCertState = APPCERT_LOADING;
        Table[0].QueryRoutine = BasepLoadAppCertDll;
        Table[0].Flags = RTL_QUERY_REGISTRY_SUBKEY;
        Table[0].Name = L"AppCertDlls";
        Status = RtlQueryRegistryValues(RTL_REGISTRY_CONTROL, L"Session Manager", Table, NULL, NULL);
        if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
            Status = STATUS_SUCCESS;
        if (!NT_SUCCESS(Status))
        {
            while (!IsListEmpty(&BasepAppCertDllsList))
            {
                PBASEP_APPCERT_DLL Dll = CONTAINING_RECORD(RemoveHeadList(&BasepAppCertDllsList), BASEP_APPCERT_DLL, Entry);

                RtlFreeHeap(RtlGetProcessHeap(), 0, Dll);
            }
        }
        WriteRelease(&BasepAppCertState, NT_SUCCESS(Status) ? APPCERT_LOADED : APPCERT_NOT_LOADED);
    }
    RtlLeaveCriticalSection(&gcsAppCert);
    return Status;
}

NTSTATUS
BasepCheckAppCertDlls(
    _In_ PCWSTR ImagePath)
{
    PLIST_ENTRY Entry;
    NTSTATUS Status, Answer;

    Status = BasepLoadAppCertDlls();
    if (!NT_SUCCESS(Status))
        return Status;

    /* Entries are only added while the list is loaded, and never freed after that */
    for (Entry = BasepAppCertDllsList.Flink; Entry != &BasepAppCertDllsList; Entry = Entry->Flink)
    {
        Answer = CONTAINING_RECORD(Entry, BASEP_APPCERT_DLL, Entry)->Notify(ImagePath, APPCERT_IMAGE_OK_TO_RUN);
        if (!NT_SUCCESS(Answer) && NT_SUCCESS(Status))
            Status = Answer;
    }
    for (Entry = BasepAppCertDllsList.Flink; Entry != &BasepAppCertDllsList; Entry = Entry->Flink)
    {
        CONTAINING_RECORD(Entry, BASEP_APPCERT_DLL, Entry)->Notify(ImagePath, NT_SUCCESS(Status) ? APPCERT_CREATION_ALLOWED :
                                                                                                APPCERT_CREATION_DENIED);
    }
    return Status;
}
