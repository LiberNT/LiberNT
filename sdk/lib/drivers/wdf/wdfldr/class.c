/*
 * PROJECT:     ReactOS WdfLdr driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WdfLdr driver - class functions
 * COPYRIGHT:   Copyright 2019 Max Korostil <mrmks04@yandex.ru>
 *              Copyright 2021 Victor Perevertkin <victor.perevertkin@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wdfloader.h"

NTSTATUS
ClassOpen(
    _Inout_ PCLASS_MODULE ClassModule,
    _In_opt_ PUNICODE_STRING ObjectName)
{
    PDEVICE_OBJECT deviceObject;
    NTSTATUS status;

    if (ObjectName == NULL)
        return STATUS_SUCCESS;

    status = IoGetDeviceObjectPointer(ObjectName, FILE_READ_DATA, &ClassModule->ClassFileObject, &deviceObject);
    if (NT_SUCCESS(status))
        ClassModule->ClassDriverObject = deviceObject->DriverObject;

    return status;
}

VOID
ClassClose(
    _Inout_ PCLASS_MODULE ClassModule)
{
    if (ClassModule->ClassFileObject != NULL)
    {
        ObDereferenceObject(ClassModule->ClassFileObject);
        ClassModule->ClassFileObject = NULL;
        ClassModule->ClassDriverObject = NULL;
    }
}

static
VOID
ClassFree(
    _In_ PCLASS_MODULE ClassModule)
{
    ASSERT(IsListEmpty(&ClassModule->ClientsListHead));

    ClassClose(ClassModule);

    if (ClassModule->Service.Buffer != NULL)
        ExFreePoolWithTag(ClassModule->Service.Buffer, WDFLDR_TAG);

    if (ClassModule->ImageName.Buffer != NULL)
        ExFreePoolWithTag(ClassModule->ImageName.Buffer, WDFLDR_TAG);

    ExDeleteResourceLite(&ClassModule->ClientsListLock);
    ExFreePoolWithTag(ClassModule, WDFLDR_TAG);
}

VOID
ClassReference(
    _In_ PCLASS_MODULE ClassModule)
{
    FxLdrAcquireLoadedModuleLock();
    InterlockedIncrement(&ClassModule->ClassRefCount);
    FxLdrReleaseLoadedModuleLock();
}

VOID
ClassDereference(
    _In_ PCLASS_MODULE ClassModule)
{
    LONG references;

    FxLdrAcquireLoadedModuleLock();
    references = InterlockedDecrement(&ClassModule->ClassRefCount);
    ASSERT(references >= 0);
    if (references == 0 && !IsListEmpty(&ClassModule->LibraryLinkage))
        RemoveEntryList(&ClassModule->LibraryLinkage);
    FxLdrReleaseLoadedModuleLock();

    if (references == 0)
        ClassFree(ClassModule);
}

static
VOID
ClassAcquireLoaderLock(
    _In_ PCLASS_MODULE ClassModule)
{
    KeWaitForSingleObject(&ClassModule->LoaderEvent, Executive, KernelMode, FALSE, NULL);
}

VOID
ClassReleaseLoaderLock(
    _In_ PCLASS_MODULE ClassModule)
{
    KeSetEvent(&ClassModule->LoaderEvent, IO_NO_INCREMENT, FALSE);
}

VOID
ClassSetLibraryInfo(
    _Inout_ PCLASS_MODULE ClassModule,
    _In_ PWDF_CLASS_LIBRARY_INFO ClassLibInfo)
{
    ClassModule->ClassLibraryInfo = ClassLibInfo;
    ClassModule->Version = ClassLibInfo->Version;
}

static
NTSTATUS
ClassInitialize(
    _Inout_ PCLASS_MODULE ClassModule,
    _In_ PUNICODE_STRING ServicePath)
{
    NTSTATUS status;

    ClassModule->Service.Buffer = ExAllocatePoolZero(PagedPool, ServicePath->MaximumLength, WDFLDR_TAG);
    if (ClassModule->Service.Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    ClassModule->Service.MaximumLength = ServicePath->MaximumLength;
    RtlCopyUnicodeString(&ClassModule->Service, ServicePath);

    status = GetImageName(ServicePath, &ClassModule->ImageName);
    if (!NT_SUCCESS(status))
        return status;

    ClassModule->IsBootDriver = ServiceCheckBootStart(&ClassModule->Service);
    return GetImageInfo(&ClassModule->ImageName, &ClassModule->ImageAddress, &ClassModule->ImageSize);
}

_Requires_exclusive_lock_held_(WdfLdrGlobals.LoadedModulesListLock)
NTSTATUS
ClassCreate(
    _In_opt_ PWDF_CLASS_LIBRARY_INFO ClassLibInfo,
    _In_ PLIBRARY_MODULE LibModule,
    _In_ PUNICODE_STRING ServicePath,
    _Out_ PCLASS_MODULE* ClassModule)
{
    PCLASS_MODULE classModule;
    NTSTATUS status;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&WdfLdrGlobals.LoadedModulesListLock));

    *ClassModule = NULL;

    classModule = ExAllocatePoolZero(NonPagedPool, sizeof(*classModule), WDFLDR_TAG);
    if (classModule == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    status = ExInitializeResourceLite(&classModule->ClientsListLock);
    if (!NT_SUCCESS(status))
    {
        ExFreePoolWithTag(classModule, WDFLDR_TAG);
        return status;
    }

    classModule->Library = LibModule;
    classModule->ClassRefCount = 1;
    classModule->ImplicitlyLoaded = (ClassLibInfo == NULL);
    InitializeListHead(&classModule->ClientsListHead);
    KeInitializeEvent(&classModule->LoaderEvent, SynchronizationEvent, FALSE);

    if (ClassLibInfo != NULL)
        ClassSetLibraryInfo(classModule, ClassLibInfo);

    status = ClassInitialize(classModule, ServicePath);
    if (!NT_SUCCESS(status))
    {
        __DBGPRINT(("ERROR: No module for the class library %wZ, status 0x%x\n", ServicePath, status));
        ClassFree(classModule);
        return status;
    }

    InsertHeadList(&LibModule->ClassListHead, &classModule->LibraryLinkage);
    *ClassModule = classModule;
    return STATUS_SUCCESS;
}

_Requires_exclusive_lock_held_(WdfLdrGlobals.LoadedModulesListLock)
PCLASS_MODULE
FindClassByServicePathLocked(
    _In_ PUNICODE_STRING ServicePath)
{
    UNICODE_STRING wantedName, name;
    PLIST_ENTRY libraryEntry, classEntry;

    GetNameFromPath(ServicePath, &wantedName);

    for (libraryEntry = WdfLdrGlobals.LoadedModulesList.Flink;
         libraryEntry != &WdfLdrGlobals.LoadedModulesList;
         libraryEntry = libraryEntry->Flink)
    {
        PLIBRARY_MODULE libModule = CONTAINING_RECORD(libraryEntry, LIBRARY_MODULE, LibraryListEntry);

        for (classEntry = libModule->ClassListHead.Flink;
             classEntry != &libModule->ClassListHead;
             classEntry = classEntry->Flink)
        {
            PCLASS_MODULE classModule = CONTAINING_RECORD(classEntry, CLASS_MODULE, LibraryLinkage);

            GetNameFromPath(&classModule->Service, &name);
            if (RtlEqualUnicodeString(&wantedName, &name, TRUE))
                return classModule;
        }
    }

    return NULL;
}

static
NTSTATUS
ClassFindOrCreate(
    _In_ PLIBRARY_MODULE LibModule,
    _In_ PUNICODE_STRING ServicePath,
    _Out_ PCLASS_MODULE* ClassModule,
    _Out_ PBOOLEAN Created)
{
    PCLASS_MODULE classModule;
    NTSTATUS status = STATUS_SUCCESS;

    *Created = FALSE;

    FxLdrAcquireLoadedModuleLock();

    classModule = FindClassByServicePathLocked(ServicePath);
    if (classModule == NULL)
    {
        status = ClassCreate(NULL, LibModule, ServicePath, &classModule);
        *Created = NT_SUCCESS(status);
    }
    else if (classModule->Library != LibModule)
    {
        __DBGPRINT(("ERROR: The class library %wZ belongs to another library\n", ServicePath));
        status = STATUS_REVISION_MISMATCH;
    }

    if (NT_SUCCESS(status))
        InterlockedIncrement(&classModule->ClassRefCount);

    FxLdrReleaseLoadedModuleLock();

    *ClassModule = classModule;
    return status;
}

static
NTSTATUS
ClassLoad(
    _Inout_ PCLASS_MODULE ClassModule)
{
    NTSTATUS status;

    status = ZwLoadDriver(&ClassModule->Service);

    if (ClassModule->ClassLibraryInfo != NULL &&
        (status == STATUS_IMAGE_ALREADY_LOADED ||
         status == STATUS_OBJECT_NAME_NOT_FOUND ||
         status == STATUS_OBJECT_PATH_NOT_FOUND))
    {
        return STATUS_SUCCESS;
    }

    if (NT_SUCCESS(status) && ClassModule->ClassLibraryInfo == NULL)
        status = STATUS_NOT_SAFE_MODE_DRIVER;

    if (!NT_SUCCESS(status))
    {
        __DBGPRINT(("ERROR: The class library %wZ was not loaded, status 0x%x\n", &ClassModule->Service, status));
        ClassModule->ClassLibraryInfo = NULL;
        ClassClose(ClassModule);
    }

    return status;
}

NTSTATUS
ReferenceClassVersion(
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
    _In_ PWDF_BIND_INFO BindInfo,
    _Out_ PCLASS_MODULE* ClassModule)
{
    UNICODE_STRING servicePath;
    PCLASS_MODULE classModule;
    BOOLEAN created;
    NTSTATUS status;

    *ClassModule = NULL;

    status = GetClassServicePath(ClassBindInfo, BindInfo, &servicePath);
    if (!NT_SUCCESS(status))
        return status;

    status = ClassFindOrCreate(BindInfo->Module, &servicePath, &classModule, &created);
    ExFreePoolWithTag(servicePath.Buffer, WDFLDR_TAG);
    if (!NT_SUCCESS(status))
        return status;

    if (!created)
        ClassAcquireLoaderLock(classModule);

    if (classModule->ClassLibraryInfo == NULL)
    {
        if (!created)
            ClassReference(classModule);

        status = ClassLoad(classModule);
        if (!NT_SUCCESS(status))
            ClassDereference(classModule);
    }

    if (NT_SUCCESS(status))
    {
        InterlockedIncrement(&classModule->ClientRefCount);
        ClassBindInfo->ClassModule = classModule;
        *ClassModule = classModule;
    }

    ClassReleaseLoaderLock(classModule);
    ClassDereference(classModule);
    return status;
}

VOID
DereferenceClassVersion(
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
    _In_ PWDF_COMPONENT_GLOBALS Globals)
{
    PCLASS_MODULE classModule = ClassBindInfo->ClassModule;
    LONG clients;

    if (classModule == NULL)
        return;

    if (classModule->ClassLibraryInfo != NULL && classModule->ClassLibraryInfo->ClassLibraryUnbindClient != NULL)
        classModule->ClassLibraryInfo->ClassLibraryUnbindClient(ClassBindInfo, Globals);

    ClassUnlinkClient(classModule, ClassBindInfo);

    clients = InterlockedDecrement(&classModule->ClientRefCount);
    ASSERT(clients >= 0);
    __DBGPRINT(("Dereference module %wZ, %d client references left\n", &classModule->Service, clients));

    ClassBindInfo->ClassModule = NULL;
}

PCLASS_CLIENT_MODULE
ClassClientCreate(VOID)
{
    PCLASS_CLIENT_MODULE classClient;

    classClient = ExAllocatePoolZero(NonPagedPool, sizeof(*classClient), WDFLDR_TAG);
    if (classClient != NULL)
    {
        InitializeListHead(&classClient->ClassLinkage);
        InitializeListHead(&classClient->ClientLinkage);
    }

    return classClient;
}

static
VOID
ClassAcquireClientLock(
    _In_ PCLASS_MODULE ClassModule)
{
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&ClassModule->ClientsListLock, TRUE);
}

static
VOID
ClassReleaseClientLock(
    _In_ PCLASS_MODULE ClassModule)
{
    ExReleaseResourceLite(&ClassModule->ClientsListLock);
    KeLeaveCriticalRegion();
}

static
PCLIENT_MODULE
FindClientLocked(
    _In_ PLIBRARY_MODULE LibModule,
    _In_ PWDF_BIND_INFO BindInfo)
{
    PLIST_ENTRY entry;

    for (entry = LibModule->ClientsListHead.Flink; entry != &LibModule->ClientsListHead; entry = entry->Flink)
    {
        PCLIENT_MODULE client = CONTAINING_RECORD(entry, CLIENT_MODULE, LibListEntry);

        if (client->Info == BindInfo)
            return client;
    }

    return NULL;
}

NTSTATUS
ClassLinkInClient(
    _In_ PCLASS_MODULE ClassModule,
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
    _In_ PWDF_BIND_INFO BindInfo,
    _Inout_ PCLASS_CLIENT_MODULE ClassClientModule)
{
    PCLIENT_MODULE client;

    ClassClientModule->Class = ClassModule;
    ClassClientModule->ClientClassBindInfo = ClassBindInfo;

    LibraryAcquireClientLock(ClassModule->Library);
    client = FindClientLocked(ClassModule->Library, BindInfo);
    if (client != NULL)
    {
        ClassClientModule->Client = client;
        InsertTailList(&client->ClassListHead, &ClassClientModule->ClassLinkage);
    }
    LibraryReleaseClientLock(ClassModule->Library);

    if (client == NULL)
    {
        __DBGPRINT(("ERROR: No client has the bind information %p\n", BindInfo));
        return STATUS_INVALID_DEVICE_STATE;
    }

    ClassAcquireClientLock(ClassModule);
    InsertTailList(&ClassModule->ClientsListHead, &ClassClientModule->ClientLinkage);
    ClassReleaseClientLock(ClassModule);

    return STATUS_SUCCESS;
}

static
PCLASS_CLIENT_MODULE
ClassRemoveClient(
    _In_ PCLASS_MODULE ClassModule,
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo)
{
    PCLASS_CLIENT_MODULE found = NULL;
    PLIST_ENTRY entry;

    ClassAcquireClientLock(ClassModule);
    for (entry = ClassModule->ClientsListHead.Flink; entry != &ClassModule->ClientsListHead; entry = entry->Flink)
    {
        PCLASS_CLIENT_MODULE classClient = CONTAINING_RECORD(entry, CLASS_CLIENT_MODULE, ClientLinkage);

        if (classClient->ClientClassBindInfo == ClassBindInfo)
        {
            RemoveEntryList(entry);
            found = classClient;
            break;
        }
    }
    ClassReleaseClientLock(ClassModule);

    return found;
}

VOID
ClassUnlinkClient(
    _In_ PCLASS_MODULE ClassModule,
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo)
{
    PCLASS_CLIENT_MODULE classClient;

    classClient = ClassRemoveClient(ClassModule, ClassBindInfo);
    if (classClient == NULL)
        return;

    LibraryAcquireClientLock(ClassModule->Library);
    RemoveEntryList(&classClient->ClassLinkage);
    LibraryReleaseClientLock(ClassModule->Library);

    ExFreePoolWithTag(classClient, WDFLDR_TAG);
}

static
VOID
ClassUnload(
    _In_ PCLASS_MODULE ClassModule)
{
    PWDF_CLASS_LIBRARY_INFO classLibInfo = ClassModule->ClassLibraryInfo;
    NTSTATUS status;

    if (ClassModule->IsBootDriver)
        return;

    __DBGPRINT(("Unload class library %wZ\n", &ClassModule->Service));

    if (classLibInfo != NULL && classLibInfo->ClassLibraryDeinitialize != NULL)
        classLibInfo->ClassLibraryDeinitialize();

    ClassModule->ClassLibraryInfo = NULL;
    ClassClose(ClassModule);

    status = ZwUnloadDriver(&ClassModule->Service);
    if (!NT_SUCCESS(status))
    {
        __DBGPRINT(("Unload of class library %wZ returned 0x%x, someone else may have stopped it first\n",
                    &ClassModule->Service,
                    status));
    }
}

VOID
LibraryUnloadClasses(
    _In_ PLIBRARY_MODULE LibModule)
{
    while (!IsListEmpty(&LibModule->ClassListHead))
    {
        PLIST_ENTRY entry = RemoveHeadList(&LibModule->ClassListHead);
        PCLASS_MODULE classModule = CONTAINING_RECORD(entry, CLASS_MODULE, LibraryLinkage);

        InitializeListHead(entry);
        ClassUnload(classModule);
        ClassDereference(classModule);
    }
}
