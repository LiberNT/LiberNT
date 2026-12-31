/*
 * PROJECT:     ReactOS WdfLdr driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WdfLdr driver - library functions
 * COPYRIGHT:   Copyright 2019 Max Korostil <mrmks04@yandex.ru>
 *              Copyright 2021 Victor Perevertkin <victor.perevertkin@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wdfloader.h"

VOID
LibraryFree(
    _In_ PLIBRARY_MODULE LibModule)
{
    DPRINT_TRACE_ENTRY();

    ASSERT(IsListEmpty(&LibModule->LibraryListEntry));
    ASSERT(IsListEmpty(&LibModule->ClientsListHead));

    if (LibModule->ServicePath.Buffer != NULL)
        ExFreePoolWithTag(LibModule->ServicePath.Buffer, WDFLDR_TAG);

    if (LibModule->ImageName.Buffer != NULL)
        ExFreePoolWithTag(LibModule->ImageName.Buffer, WDFLDR_TAG);

    ExDeleteResourceLite(&LibModule->ClientsListLock);
    ExFreePoolWithTag(LibModule, WDFLDR_TAG);

    DPRINT_TRACE_EXIT();
}

static
NTSTATUS
LibraryInitialize(
    _Inout_ PLIBRARY_MODULE LibModule,
    _In_opt_ PWDF_LIBRARY_INFO LibraryInfo,
    _In_ PCUNICODE_STRING ServicePath)
{
    NTSTATUS status;

    LibModule->LibraryRefCount = 1;
    LibModule->ImplicitlyLoaded = (LibraryInfo == NULL);
    LibModule->IsBootDriver = ServiceCheckBootStart((PUNICODE_STRING)ServicePath);
    LibModule->LoaderThread = KeGetCurrentThread();
    KeInitializeEvent(&LibModule->LoaderEvent, SynchronizationEvent, FALSE);

    if (LibraryInfo != NULL)
    {
        LibModule->LibraryInfo = LibraryInfo;
        LibModule->Version = LibraryInfo->Version;
        DPRINT_VERBOSE(("Library info provided: Version %d.%d.%d\n",
                       LibraryInfo->Version.Major,
                       LibraryInfo->Version.Minor,
                       LibraryInfo->Version.Build));
    }

    LibModule->ServicePath.Buffer = ExAllocatePoolZero(PagedPool, ServicePath->MaximumLength, WDFLDR_TAG);
    if (LibModule->ServicePath.Buffer == NULL)
    {
        DPRINT_ERROR(("Failed to allocate service path buffer\n"));
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    LibModule->ServicePath.MaximumLength = ServicePath->MaximumLength;
    RtlCopyUnicodeString(&LibModule->ServicePath, ServicePath);
    ASSERT(LibModule->ServicePath.Length == ServicePath->Length);

    status = GetImageName(ServicePath, &LibModule->ImageName);
    if (!NT_SUCCESS(status))
    {
        DPRINT_ERROR(("Failed to get image name from service path\n"));
        return status;
    }

    status = GetImageInfo(&LibModule->ImageName, &LibModule->ImageAddress, &LibModule->ImageSize);
    if (!NT_SUCCESS(status))
    {
        DPRINT_ERROR(("GetImageInfo failed with status 0x%x\n", status));
    }

    return status;
}

_Requires_exclusive_lock_held_(WdfLdrGlobals.LoadedModulesListLock)
NTSTATUS
LibraryCreate(
    _In_opt_ PWDF_LIBRARY_INFO LibraryInfo,
    _In_ PCUNICODE_STRING ServicePath,
    _Out_ PLIBRARY_MODULE* OutLibraryModule)
{
    NTSTATUS status;
    PLIBRARY_MODULE libModule;

    DPRINT_TRACE_ENTRY();

    ASSERT(ExIsResourceAcquiredExclusiveLite(&WdfLdrGlobals.LoadedModulesListLock));

    *OutLibraryModule = NULL;

    libModule = ExAllocatePoolZero(NonPagedPool, sizeof(*libModule), WDFLDR_TAG);
    if (libModule == NULL)
    {
        DPRINT_ERROR(("Failed to allocate library module structure\n"));
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    InitializeListHead(&libModule->LibraryListEntry);
    InitializeListHead(&libModule->ClientsListHead);
    InitializeListHead(&libModule->ClassListHead);

    status = ExInitializeResourceLite(&libModule->ClientsListLock);
    if (!NT_SUCCESS(status))
    {
        DPRINT_ERROR(("ExInitializeResourceLite failed with status 0x%x\n", status));
        ExFreePoolWithTag(libModule, WDFLDR_TAG);
        return status;
    }

    status = LibraryInitialize(libModule, LibraryInfo, ServicePath);
    if (!NT_SUCCESS(status))
    {
        LibraryFree(libModule);
        return status;
    }

    InsertHeadList(&WdfLdrGlobals.LoadedModulesList, &libModule->LibraryListEntry);
    *OutLibraryModule = libModule;

    DPRINT_VERBOSE(("Successfully created library module %wZ (Image: %wZ, Base: %p, Size: 0x%x)\n",
                   &libModule->ServicePath,
                   &libModule->ImageName,
                   libModule->ImageAddress,
                   libModule->ImageSize));
    DPRINT_TRACE_EXIT();
    return STATUS_SUCCESS;
}

NTSTATUS
LibraryOpen(
    _Inout_ PLIBRARY_MODULE LibModule,
    _In_ PCUNICODE_STRING ObjectName)
{
    NTSTATUS status;
    PDEVICE_OBJECT deviceObject;

    if (ObjectName == NULL)
        return STATUS_SUCCESS;

    status = IoGetDeviceObjectPointer((PUNICODE_STRING)ObjectName,
                                      FILE_READ_DATA,
                                      &LibModule->LibraryFileObject,
                                      &deviceObject);
    if (NT_SUCCESS(status))
        LibModule->LibraryDriverObject = deviceObject->DriverObject;

    return status;
}

VOID
LibraryClose(
    _Inout_ PLIBRARY_MODULE LibModule)
{
    if (LibModule->LibraryFileObject != NULL)
    {
        ObDereferenceObject(LibModule->LibraryFileObject);
        LibModule->LibraryFileObject = NULL;
    }
}

VOID
LibraryReference(
    _In_ PLIBRARY_MODULE LibModule)
{
    LONG references;

    FxLdrAcquireLoadedModuleLock();
    references = InterlockedIncrement(&LibModule->LibraryRefCount);
    ASSERT(references > 1);
    FxLdrReleaseLoadedModuleLock();
}

VOID
LibraryDereference(
    _In_ PLIBRARY_MODULE LibModule)
{
    LONG references;

    FxLdrAcquireLoadedModuleLock();
    references = InterlockedDecrement(&LibModule->LibraryRefCount);
    ASSERT(references >= 0);
    if (references == 0 && !IsListEmpty(&LibModule->LibraryListEntry))
    {
        RemoveEntryList(&LibModule->LibraryListEntry);
        InitializeListHead(&LibModule->LibraryListEntry);
    }
    FxLdrReleaseLoadedModuleLock();

    if (references == 0)
    {
        LibraryClose(LibModule);
        LibraryFree(LibModule);
    }
}

static
BOOLEAN
LibraryReleaseClient(
    _In_ PLIBRARY_MODULE LibModule,
    _In_ BOOLEAN Discard)
{
    BOOLEAN removed = FALSE;
    LONG clients;

    FxLdrAcquireLoadedModuleLock();
    clients = InterlockedDecrement(&LibModule->ClientRefCount);
    ASSERT(clients >= 0);
    if ((Discard || (clients == 0 && !LibModule->IsBootDriver)) &&
        !IsListEmpty(&LibModule->LibraryListEntry))
    {
        RemoveEntryList(&LibModule->LibraryListEntry);
        InitializeListHead(&LibModule->LibraryListEntry);
        removed = TRUE;
    }
    FxLdrReleaseLoadedModuleLock();

    __DBGPRINT(("Dereference module %wZ, %d references left\n", &LibModule->ServicePath, clients));

    return removed;
}

static
VOID
LibraryClientDereference(
    _In_ PLIBRARY_MODULE LibModule)
{
    if (LibraryReleaseClient(LibModule, FALSE))
        LibraryUnload(LibModule);
}

NTSTATUS
LibraryFindOrLoad(
    _In_ PCUNICODE_STRING ServicePath,
    _Out_ PLIBRARY_MODULE* LibModule)
{
    NTSTATUS status = STATUS_SUCCESS;
    PLIBRARY_MODULE libModule;
    BOOLEAN created = FALSE;

    *LibModule = NULL;

    FxLdrAcquireLoadedModuleLock();
    libModule = FindLibraryByServicePathLocked(ServicePath);
    if (libModule == NULL)
    {
        status = LibraryCreate(NULL, ServicePath, &libModule);
        created = NT_SUCCESS(status);
    }

    if (libModule != NULL)
    {
        InterlockedIncrement(&libModule->LibraryRefCount);
        InterlockedIncrement(&libModule->ClientRefCount);
    }
    FxLdrReleaseLoadedModuleLock();

    if (!created)
    {
        *LibModule = libModule;
        return status;
    }

    /* TODO: wait for a library that is being unloaded and load it again; ZwLoadDriver fails while its driver is there */
    status = ZwLoadDriver((PUNICODE_STRING)ServicePath);
    if (!NT_SUCCESS(status))
    {
        __DBGPRINT(("ZwLoadDriver(%wZ) failed with status %x\n", ServicePath, status));
    }
    else if (libModule->LibraryInfo == NULL)
    {
        __DBGPRINT(("ZwLoadDriver(%wZ) succeeded but no library information was returned\n", ServicePath));
        status = STATUS_NOT_SAFE_MODE_DRIVER;
    }

    if (!NT_SUCCESS(status))
    {
        libModule->LibraryInfo = NULL;
        if (LibraryReleaseClient(libModule, TRUE))
            LibraryDereference(libModule);
        LibraryDereference(libModule);
        return status;
    }

    *LibModule = libModule;
    return STATUS_SUCCESS;
}

VOID
LibraryUnload(
    _In_ PLIBRARY_MODULE LibModule)
{
    NTSTATUS status;

    ASSERT(IsListEmpty(&LibModule->LibraryListEntry));

    if (LibModule->IsBootDriver)
        return;

    if (LibModule->LibraryInfo != NULL)
    {
        status = LibModule->LibraryInfo->LibraryDecommission();
        if (!NT_SUCCESS(status))
        {
            __DBGPRINT(("LibraryDecommission failed %X\n", status));
        }

        LibModule->LibraryInfo = NULL;
        LibraryClose(LibModule);

        __DBGPRINT(("Unloading library %wZ\n", &LibModule->ServicePath));

        status = ZwUnloadDriver(&LibModule->ServicePath);
        if (!NT_SUCCESS(status))
        {
            __DBGPRINT(("unload of %wZ returned 0x%x (this may not be a true error if someone else attempted to stop"
                        " the service first)\n",
                        &LibModule->ServicePath,
                        status));
        }
    }

    LibraryDereference(LibModule);
}

/* A thread that is suspended with this lock would stop every bind and unbind of the library */
BOOLEAN
LibraryAcquireClientLock(
    _In_ PLIBRARY_MODULE LibModule)
{
    ExEnterCriticalRegionAndAcquireResourceExclusive(&LibModule->ClientsListLock);
    return TRUE;
}

VOID
LibraryReleaseClientLock(
    _In_ PLIBRARY_MODULE LibModule)
{
    ASSERT(ExIsResourceAcquiredExclusiveLite(&LibModule->ClientsListLock));
    ExReleaseResourceAndLeaveCriticalRegion(&LibModule->ClientsListLock);
}

static
VOID
ClientFree(
    _In_ PCLIENT_MODULE ClientModule)
{
    if (ClientModule->ImageName.Buffer != NULL)
        ExFreePoolWithTag(ClientModule->ImageName.Buffer, WDFLDR_TAG);

    ExFreePoolWithTag(ClientModule, WDFLDR_TAG);
}

static
NTSTATUS
ClientCreate(
    _In_ PCUNICODE_STRING ServicePath,
    _In_ PWDF_BIND_INFO BindInfo,
    _In_ PVOID Context,
    _Out_ PCLIENT_MODULE* OutClientModule)
{
    NTSTATUS status;
    PCLIENT_MODULE clientModule;

    *OutClientModule = NULL;

    clientModule = ExAllocatePoolZero(NonPagedPool, sizeof(*clientModule), WDFLDR_TAG);
    if (clientModule == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    clientModule->Context = Context;
    clientModule->Info = BindInfo;
    InitializeListHead(&clientModule->ClassListHead);
    InitializeListHead(&clientModule->LibListEntry);

    status = GetImageName(ServicePath, &clientModule->ImageName);
    if (NT_SUCCESS(status))
    {
        __DBGPRINT(("Client Image Name: %wZ\n", &clientModule->ImageName));

        status = GetImageInfo(&clientModule->ImageName, &clientModule->ImageAddr, &clientModule->ImageSize);
        if (!NT_SUCCESS(status))
        {
            ClientFree(clientModule);
            return status;
        }
    }

    *OutClientModule = clientModule;
    return STATUS_SUCCESS;
}

NTSTATUS
LibraryLinkInClient(
    _In_ PLIBRARY_MODULE LibModule,
    _In_ PUNICODE_STRING ServicePath,
    _In_ PWDF_BIND_INFO BindInfo,
    _In_ PVOID Context,
    _Out_ PCLIENT_MODULE* OutClientModule)
{
    NTSTATUS status;
    PCLIENT_MODULE clientModule;

    status = ClientCreate(ServicePath, BindInfo, Context, &clientModule);
    *OutClientModule = clientModule;
    if (!NT_SUCCESS(status))
    {
        __DBGPRINT(("ERROR: Client module NOT linked, status 0x%x\n", status));
        BindInfo->Module = NULL;
        LibraryClientDereference(LibModule);
        return status;
    }

    LibraryAcquireClientLock(LibModule);
    InsertHeadList(&LibModule->ClientsListHead, &clientModule->LibListEntry);
    LibraryReleaseClientLock(LibModule);

    return STATUS_SUCCESS;
}

BOOLEAN
LibraryUnlinkClient(
    _In_ PLIBRARY_MODULE LibModule,
    _In_ PWDF_BIND_INFO BindInfo)
{
    PCLIENT_MODULE clientModule = NULL;
    PLIST_ENTRY entry;

    LibraryAcquireClientLock(LibModule);
    for (entry = LibModule->ClientsListHead.Flink;
         entry != &LibModule->ClientsListHead;
         entry = entry->Flink)
    {
        PCLIENT_MODULE candidate = CONTAINING_RECORD(entry, CLIENT_MODULE, LibListEntry);

        if (candidate->Info == BindInfo)
        {
            RemoveEntryList(&candidate->LibListEntry);
            clientModule = candidate;
            break;
        }
    }
    LibraryReleaseClientLock(LibModule);

    if (clientModule == NULL)
    {
        __DBGPRINT(("ERROR: Client module %p, bind %p NOT found\n", LibModule, BindInfo));
        return FALSE;
    }

    ClientFree(clientModule);
    LibraryClientDereference(LibModule);
    return TRUE;
}

_Requires_lock_held_(WdfLdrGlobals.LoadedModulesListLock)
PLIBRARY_MODULE
FindLibraryByServicePathLocked(
    _In_ PCUNICODE_STRING ServicePath)
{
    UNICODE_STRING serviceName;
    PLIST_ENTRY entry;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&WdfLdrGlobals.LoadedModulesListLock));

    GetNameFromPath(ServicePath, &serviceName);

    for (entry = WdfLdrGlobals.LoadedModulesList.Flink;
         entry != &WdfLdrGlobals.LoadedModulesList;
         entry = entry->Flink)
    {
        PLIBRARY_MODULE libModule = CONTAINING_RECORD(entry, LIBRARY_MODULE, LibraryListEntry);
        UNICODE_STRING libraryName;

        GetNameFromPath(&libModule->ServicePath, &libraryName);
        if (RtlEqualUnicodeString(&serviceName, &libraryName, TRUE))
            return libModule;
    }

    return NULL;
}

_Requires_lock_held_(WdfLdrGlobals.LoadedModulesListLock)
NTSTATUS
NTAPI
FindModuleByClientService(
    _In_ PUNICODE_STRING RegistryPath,
    _Out_ PLIBRARY_MODULE* Library)
{
    NTSTATUS status;
    UNICODE_STRING imageName;
    PLIST_ENTRY entry;

    DPRINT_TRACE_ENTRY();

    if (!RegistryPath || !Library)
        return STATUS_INVALID_PARAMETER;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&WdfLdrGlobals.LoadedModulesListLock));

    *Library = NULL;

    status = GetImageName(RegistryPath, &imageName);
    if (!NT_SUCCESS(status))
    {
        DPRINT(("GetImageName for %wZ failed with status 0x%x\n", RegistryPath, status));
        return status;
    }

    status = STATUS_NOT_FOUND;
    for (entry = WdfLdrGlobals.LoadedModulesList.Flink;
         entry != &WdfLdrGlobals.LoadedModulesList;
         entry = entry->Flink)
    {
        PLIBRARY_MODULE libModule = CONTAINING_RECORD(entry, LIBRARY_MODULE, LibraryListEntry);

        if (RtlEqualUnicodeString(&imageName, &libModule->ImageName, TRUE))
        {
            *Library = libModule;
            status = STATUS_SUCCESS;
            break;
        }
    }

    ExFreePoolWithTag(imageName.Buffer, WDFLDR_TAG);

    DPRINT_TRACE_EXIT();
    return status;
}
