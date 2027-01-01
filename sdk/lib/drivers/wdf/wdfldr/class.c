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

/* Without an interface the class library is still to be loaded */
static
VOID
ClassSetInterface(
    _Inout_ PCLASS_LIBRARY Class,
    _In_opt_ PWDF_CLASS_LIBRARY_INFO Interface)
{
    Class->Interface = Interface;
    if (Interface)
        Class->Version = Interface->Version;
}

/* The caller gets the load lock with the new class library */
static
NTSTATUS
ClassCreate(
    _Inout_ PLIBRARY_MODULE Library,
    _In_ PCUNICODE_STRING Service,
    _In_opt_ PWDF_CLASS_LIBRARY_INFO Interface,
    _Outptr_ PCLASS_LIBRARY *Class)
{
    NTSTATUS Status;

    C_ASSERT(FIELD_OFFSET(CLASS_LIBRARY, Driver) == 0);

    Status = DriverCreate(sizeof(**Class), Service, (PVOID *)Class);
    if (!NT_SUCCESS(Status))
        return Status;

    (*Class)->Library = Library;
    KeInitializeEvent(&(*Class)->LoadLock, SynchronizationEvent, FALSE);
    ClassSetInterface(*Class, Interface);
    InsertHeadList(&Library->ClassList, &(*Class)->Driver.ListEntry);

    return STATUS_SUCCESS;
}

static
VOID
ClassLockLoad(
    _Inout_ PCLASS_LIBRARY Class)
{
    KeWaitForSingleObject(&Class->LoadLock, Executive, KernelMode, FALSE, NULL);
}

static
VOID
ClassUnlockLoad(
    _Inout_ PCLASS_LIBRARY Class)
{
    KeSetEvent(&Class->LoadLock, IO_NO_INCREMENT, FALSE);
}

static
PCLASS_LIBRARY
ClassFind(
    _In_ PCUNICODE_STRING Service)
{
    PLIBRARY_MODULE Library;
    PCLASS_LIBRARY Class;

    FOR_EACH_ENTRY(Library, &Loader.LibraryList, LIBRARY_MODULE, Driver.ListEntry)
    {
        Class = DriverFind(&Library->ClassList, Service);
        if (Class)
            return Class;
    }

    return NULL;
}

/* A class driver that comes on its own is a client of its framework library by now */
static
NTSTATUS
ClassFindOrAdd(
    _In_ PCUNICODE_STRING Service,
    _In_ PWDF_CLASS_LIBRARY_INFO Interface,
    _Outptr_ PCLASS_LIBRARY *Class,
    _Out_ PBOOLEAN IsNew)
{
    PLIBRARY_MODULE Library;
    NTSTATUS Status = STATUS_SUCCESS;

    LoaderLock(&Loader.Lock);

    *Class = ClassFind(Service);
    *IsNew = !*Class;
    if (*Class)
    {
        PLOADER_DRIVER Driver = &(*Class)->Driver;

        ClassSetInterface(*Class, Interface);
        ImageFind(&Driver->Image, &Driver->ImageBase, &Driver->ImageSize);
    }
    else
    {
        Status = LibraryOfClient(Service, &Library);
        if (NT_SUCCESS(Status))
            Status = ClassCreate(Library, Service, Interface, Class);
    }

    if (NT_SUCCESS(Status))
        (*Class)->Driver.References++;

    LoaderUnlock(&Loader.Lock);

    return Status;
}

NTSTATUS
ClassRegister(
    _In_ PCUNICODE_STRING Service,
    _In_ PWDF_CLASS_LIBRARY_INFO Interface,
    _In_opt_ PCUNICODE_STRING DeviceName)
{
    PCLASS_LIBRARY Class;
    BOOLEAN IsNew;
    NTSTATUS Status;

    Status = ClassFindOrAdd(Service, Interface, &Class, &IsNew);
    if (NT_SUCCESS(Status))
    {
        Status = DriverOpenDevice(&Class->Driver, DeviceName);
        if (NT_SUCCESS(Status) && Interface->ClassLibraryInitialize)
            Status = Interface->ClassLibraryInitialize();

        if (!NT_SUCCESS(Status))
        {
            ClassSetInterface(Class, NULL);
            DriverCloseDevice(&Class->Driver);
            if (IsNew)
                DriverRelease(&Class->Driver);
        }

        /* A class library that was made for a client is locked by the thread that loads it */
        if (IsNew)
            ClassUnlockLoad(Class);

        DriverRelease(&Class->Driver);
    }

    if (!NT_SUCCESS(Status))
        LoaderError("The class library %wZ does not start, status 0x%x\n", Service, Status);

    return Status;
}

/* The driver calls WdfRegisterClassLibrary while it is loaded, or has done so before */
static
NTSTATUS
ClassLoad(
    _Inout_ PCLASS_LIBRARY Class)
{
    PUNICODE_STRING Service = &Class->Driver.Service;
    NTSTATUS Status;

    Status = ZwLoadDriver(Service);

    if (!Class->Interface)
    {
        if (NT_SUCCESS(Status))
            Status = STATUS_NOT_SAFE_MODE_DRIVER;
    }
    else if (Status == STATUS_IMAGE_ALREADY_LOADED || Status == STATUS_OBJECT_NAME_NOT_FOUND ||
             Status == STATUS_OBJECT_PATH_NOT_FOUND)
    {
        Status = STATUS_SUCCESS;
    }

    if (!NT_SUCCESS(Status))
    {
        LoaderError("The class library %wZ is not there after loading it, status 0x%x\n", Service, Status);

        ClassSetInterface(Class, NULL);
        DriverCloseDevice(&Class->Driver);
    }

    return Status;
}

/* The load lock is taken, and the class library has a reference for the caller */
static
NTSTATUS
ClassFindForClient(
    _Inout_ PLIBRARY_MODULE Library,
    _In_ PCUNICODE_STRING Service,
    _Outptr_ PCLASS_LIBRARY *Class,
    _Out_ PBOOLEAN IsNew)
{
    NTSTATUS Status = STATUS_SUCCESS;

    LoaderLock(&Loader.Lock);

    *Class = ClassFind(Service);
    *IsNew = !*Class;
    if (*IsNew)
        Status = ClassCreate(Library, Service, NULL, Class);
    else if ((*Class)->Library != Library)
        Status = STATUS_REVISION_MISMATCH;

    if (NT_SUCCESS(Status))
        (*Class)->Driver.References++;

    LoaderUnlock(&Loader.Lock);

    if (NT_SUCCESS(Status) && !*IsNew)
        ClassLockLoad(*Class);

    return Status;
}

static
NTSTATUS
ClassGet(
    _In_ PWDF_BIND_INFO BindInfo,
    _Inout_ PWDF_CLASS_BIND_INFO ClassBindInfo)
{
    UNICODE_STRING Service;
    PCLASS_LIBRARY Class;
    BOOLEAN IsNew;
    NTSTATUS Status;

    Status = ServiceOfClass(ClassBindInfo, BindInfo, &Service);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ClassFindForClient(BindInfo->Module, &Service, &Class, &IsNew);
    ExFreePoolWithTag(Service.Buffer, LOADER_TAG);
    if (!NT_SUCCESS(Status))
        return Status;

    if (!Class->Interface)
    {
        /* A load that failed has taken the reference of the list away, so the next one brings it back */
        if (!IsNew)
            DriverReference(&Class->Driver);

        Status = ClassLoad(Class);
        if (!NT_SUCCESS(Status))
            DriverRelease(&Class->Driver);
    }

    if (NT_SUCCESS(Status))
    {
        InterlockedIncrement(&Class->Driver.Clients);
        ClassBindInfo->ClassModule = Class;
    }

    ClassUnlockLoad(Class);
    DriverRelease(&Class->Driver);
    return Status;
}

static
NTSTATUS
ClassAddUse(
    _Inout_ PCLASS_LIBRARY Class,
    _In_ PWDF_BIND_INFO BindInfo,
    _In_ PCLASS_USE Use)
{
    PERESOURCE LibraryLock = &Class->Library->Driver.ClientLock;
    PLIBRARY_CLIENT Client;

    LoaderLock(LibraryLock);
    Client = LibraryFindClient(Class->Library, BindInfo);
    if (Client)
        InsertTailList(&Client->UseList, &Use->InClient);
    LoaderUnlock(LibraryLock);

    if (!Client)
        return STATUS_INVALID_DEVICE_STATE;

    LoaderLock(&Class->Driver.ClientLock);
    InsertTailList(&Class->Driver.ClientList, &Use->InClass);
    LoaderUnlock(&Class->Driver.ClientLock);

    return STATUS_SUCCESS;
}

static
VOID
ClassRemoveUse(
    _Inout_ PCLASS_LIBRARY Class,
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo)
{
    PERESOURCE LibraryLock = &Class->Library->Driver.ClientLock;
    PLIST_ENTRY List = &Class->Driver.ClientList;
    PCLASS_USE Use;
    BOOLEAN Found = FALSE;

    LoaderLock(&Class->Driver.ClientLock);
    FOR_EACH_ENTRY(Use, List, CLASS_USE, InClass)
    {
        Found = Use->BindInfo == ClassBindInfo;
        if (Found)
        {
            RemoveEntryList(&Use->InClass);
            break;
        }
    }
    LoaderUnlock(&Class->Driver.ClientLock);

    /* A bind that failed early has nothing to remove */
    if (!Found)
        return;

    LoaderLock(LibraryLock);
    RemoveEntryList(&Use->InClient);
    LoaderUnlock(LibraryLock);

    ExFreePoolWithTag(Use, LOADER_TAG);
}

NTSTATUS
ClassAddClient(
    _In_ PWDF_BIND_INFO BindInfo,
    _In_ PWDF_COMPONENT_GLOBALS Globals,
    _Inout_ PWDF_CLASS_BIND_INFO ClassBindInfo)
{
    PCLASS_LIBRARY Class;
    PCLASS_USE Use;
    NTSTATUS Status;

    Use = ExAllocatePoolZero(NonPagedPool, sizeof(*Use), LOADER_TAG);
    if (!Use)
        return STATUS_INSUFFICIENT_RESOURCES;

    Use->BindInfo = ClassBindInfo;

    Status = ClassGet(BindInfo, ClassBindInfo);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Use, LOADER_TAG);
        return Status;
    }

    Class = ClassBindInfo->ClassModule;

    Status = ClassAddUse(Class, BindInfo, Use);
    if (!NT_SUCCESS(Status))
        ExFreePoolWithTag(Use, LOADER_TAG);
    else if (Class->Interface)
        Status = Class->Interface->ClassLibraryBindClient(ClassBindInfo, Globals);
    else
        Status = STATUS_DRIVER_INTERNAL_ERROR;

    if (!NT_SUCCESS(Status))
    {
        LoaderError("The class library %S does not take the client, status 0x%x\n", ClassBindInfo->ClassName, Status);
        ClassRemoveClient(Globals, ClassBindInfo);
    }

    return Status;
}

/* TODO: unload a class library that is no boot driver with its last client; it stays until its library goes */
VOID
ClassRemoveClient(
    _In_ PWDF_COMPONENT_GLOBALS Globals,
    _Inout_ PWDF_CLASS_BIND_INFO ClassBindInfo)
{
    PCLASS_LIBRARY Class = ClassBindInfo->ClassModule;
    LONG Clients;

    if (!Class)
        return;

    if (Class->Interface && Class->Interface->ClassLibraryUnbindClient)
        Class->Interface->ClassLibraryUnbindClient(ClassBindInfo, Globals);

    ClassRemoveUse(Class, ClassBindInfo);

    Clients = InterlockedDecrement(&Class->Driver.Clients);
    ASSERT(Clients >= 0);
    LoaderDetail("The class library %wZ has %d clients left\n", &Class->Driver.Service, Clients);

    ClassBindInfo->ClassModule = NULL;
}

/* One that was started at boot stays loaded, only the loader forgets it */
static
VOID
ClassUnload(
    _Inout_ PCLASS_LIBRARY Class)
{
    PWDF_CLASS_LIBRARY_INFO Interface = Class->Interface;

    if (Class->Driver.IsBootStart)
        return;

    if (Interface && Interface->ClassLibraryDeinitialize)
        Interface->ClassLibraryDeinitialize();

    ClassSetInterface(Class, NULL);
    DriverUnload(&Class->Driver);
}

VOID
ClassUnloadAll(
    _Inout_ PLIBRARY_MODULE Library)
{
    while (!IsListEmpty(&Library->ClassList))
    {
        PCLASS_LIBRARY Class = CONTAINING_RECORD(RemoveHeadList(&Library->ClassList), CLASS_LIBRARY, Driver.ListEntry);

        InitializeListHead(&Class->Driver.ListEntry);
        ClassUnload(Class);
        DriverRelease(&Class->Driver);
    }
}
