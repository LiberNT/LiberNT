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

/* Without an interface the library is still to be loaded */
static
VOID
LibrarySetInterface(
    _Inout_ PLIBRARY_MODULE Library,
    _In_opt_ PWDF_LIBRARY_INFO Interface)
{
    Library->Interface = Interface;
    if (Interface)
        Library->Version = Interface->Version;
}

static
NTSTATUS
LibraryCreate(
    _In_ PCUNICODE_STRING Service,
    _In_opt_ PWDF_LIBRARY_INFO Interface,
    _Outptr_ PLIBRARY_MODULE *Library)
{
    NTSTATUS Status;

    C_ASSERT(FIELD_OFFSET(LIBRARY_MODULE, Driver) == 0);

    Status = DriverCreate(sizeof(**Library), Service, (PVOID *)Library);
    if (!NT_SUCCESS(Status))
        return Status;

    InitializeListHead(&(*Library)->ClassList);
    LibrarySetInterface(*Library, Interface);
    InsertHeadList(&Loader.LibraryList, &(*Library)->Driver.ListEntry);

    return STATUS_SUCCESS;
}

/* A library that leaves the list here has to be unloaded, and only by the caller that gets TRUE */
static
BOOLEAN
LibraryDropClient(
    _Inout_ PLIBRARY_MODULE Library,
    _In_ BOOLEAN HasFailed)
{
    PLOADER_DRIVER Driver = &Library->Driver;
    BOOLEAN IsUnused, Leaves;

    LoaderLock(&Loader.Lock);

    ASSERT(Driver->Clients > 0);
    IsUnused = --Driver->Clients == 0 && !Driver->IsBootStart;
    Leaves = (IsUnused || HasFailed) && DriverLeaveList(Driver);

    LoaderUnlock(&Loader.Lock);

    return Leaves;
}

static
VOID
LibraryLoseClient(
    _Inout_ PLIBRARY_MODULE Library)
{
    if (LibraryDropClient(Library, FALSE))
        LibraryUnload(Library);
}

/* The driver calls WdfRegisterLibrary while it is loaded */
static
NTSTATUS
LibraryLoad(
    _Inout_ PLIBRARY_MODULE Library)
{
    PLOADER_DRIVER Driver = &Library->Driver;
    NTSTATUS Status;

    /* TODO: wait for a library that is being unloaded and load it again; ZwLoadDriver fails until then */
    Status = ZwLoadDriver(&Driver->Service);
    if (NT_SUCCESS(Status) && !Library->Interface)
        Status = STATUS_NOT_SAFE_MODE_DRIVER;

    if (!NT_SUCCESS(Status))
    {
        LoaderError("The library %wZ is not there after loading it, status 0x%x\n", &Driver->Service, Status);

        LibrarySetInterface(Library, NULL);
        if (LibraryDropClient(Library, TRUE))
            DriverRelease(Driver);
    }

    return Status;
}

NTSTATUS
LibraryGet(
    _In_ PCUNICODE_STRING Service,
    _Outptr_ PLIBRARY_MODULE *Library)
{
    BOOLEAN IsNew = FALSE;
    PLIBRARY_MODULE Found;
    NTSTATUS Status = STATUS_SUCCESS;

    LoaderLock(&Loader.Lock);

    Found = DriverFind(&Loader.LibraryList, Service);
    if (!Found)
    {
        Status = LibraryCreate(Service, NULL, &Found);
        IsNew = NT_SUCCESS(Status);
    }

    if (Found)
    {
        Found->Driver.References++;
        Found->Driver.Clients++;
    }

    LoaderUnlock(&Loader.Lock);

    /* TODO: a client that finds a library another thread is still loading has to wait for it, it is refused now */
    if (IsNew)
    {
        Status = LibraryLoad(Found);
        if (!NT_SUCCESS(Status))
        {
            DriverRelease(&Found->Driver);
            Found = NULL;
        }
    }

    *Library = Found;
    return Status;
}

NTSTATUS
LibraryRegister(
    _In_ PCUNICODE_STRING Service,
    _In_ PWDF_LIBRARY_INFO Interface,
    _In_opt_ PCUNICODE_STRING DeviceName)
{
    BOOLEAN IsNew = FALSE;
    PLIBRARY_MODULE Library;
    PLOADER_DRIVER Driver;
    NTSTATUS Status = STATUS_SUCCESS;

    LoaderLock(&Loader.Lock);

    Library = DriverFind(&Loader.LibraryList, Service);
    if (Library)
    {
        /* It was made for a client, before its image was loaded */
        LibrarySetInterface(Library, Interface);
        Status = ImageFind(&Library->Driver.Image, &Library->Driver.ImageBase, &Library->Driver.ImageSize);
    }
    else if (NT_SUCCESS(LibraryCreate(Service, Interface, &Library)))
    {
        IsNew = TRUE;
    }
    else
    {
        LoaderUnlock(&Loader.Lock);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Driver = &Library->Driver;
    Driver->References++;

    LoaderUnlock(&Loader.Lock);

    if (NT_SUCCESS(Status))
        Status = DriverOpenDevice(Driver, DeviceName);
    if (NT_SUCCESS(Status))
        Status = Interface->LibraryCommission();

    if (!NT_SUCCESS(Status))
    {
        LoaderError("The library %wZ does not start, status 0x%x\n", Service, Status);

        LibrarySetInterface(Library, NULL);
        DriverCloseDevice(Driver);
        if (IsNew)
            DriverRelease(Driver);
    }

    DriverRelease(Driver);
    return Status;
}

/* The caller has taken the library off the list. One that was started at boot stays loaded for good */
VOID
LibraryUnload(
    _Inout_ PLIBRARY_MODULE Library)
{
    PWDF_LIBRARY_INFO Interface = Library->Interface;
    NTSTATUS Status;

    ASSERT(IsListEmpty(&Library->Driver.ListEntry));

    if (Library->Driver.IsBootStart)
        return;

    if (Interface)
    {
        Status = Interface->LibraryDecommission();
        if (!NT_SUCCESS(Status))
            LoaderError("The library %wZ does not stop, status 0x%x\n", &Library->Driver.Service, Status);

        LibrarySetInterface(Library, NULL);
        DriverUnload(&Library->Driver);
    }

    DriverRelease(&Library->Driver);
}

static
VOID
ClientFree(
    _In_ PLIBRARY_CLIENT Client)
{
    if (Client->Image.Buffer)
        ExFreePoolWithTag(Client->Image.Buffer, LOADER_TAG);

    ExFreePoolWithTag(Client, LOADER_TAG);
}

/* A client whose service has no image path is accepted, it only stays without a name */
static
NTSTATUS
ClientCreate(
    _In_ PCUNICODE_STRING Service,
    _In_ PWDF_BIND_INFO BindInfo,
    _Outptr_ PLIBRARY_CLIENT *Client)
{
    PLIBRARY_CLIENT New;
    NTSTATUS Status = STATUS_SUCCESS;

    New = ExAllocatePoolZero(NonPagedPool, sizeof(*New), LOADER_TAG);
    if (!New)
        return STATUS_INSUFFICIENT_RESOURCES;

    New->BindInfo = BindInfo;
    InitializeListHead(&New->UseList);

    if (NT_SUCCESS(ServiceReadImageName(Service, &New->Image)))
        Status = ImageFind(&New->Image, &New->ImageBase, &New->ImageSize);

    if (NT_SUCCESS(Status))
        *Client = New;
    else
        ClientFree(New);

    return Status;
}

NTSTATUS
LibraryAddClient(
    _Inout_ PLIBRARY_MODULE Library,
    _In_ PCUNICODE_STRING ClientService,
    _In_ PWDF_BIND_INFO BindInfo)
{
    PLIBRARY_CLIENT Client;
    NTSTATUS Status;

    Status = ClientCreate(ClientService, BindInfo, &Client);
    if (!NT_SUCCESS(Status))
    {
        LoaderError("%wZ is no client of %wZ, status 0x%x\n", ClientService, &Library->Driver.Service, Status);
        LibraryLoseClient(Library);
        return Status;
    }

    LoaderLock(&Library->Driver.ClientLock);
    InsertHeadList(&Library->Driver.ClientList, &Client->ListEntry);
    LoaderUnlock(&Library->Driver.ClientLock);

    return STATUS_SUCCESS;
}

PLIBRARY_CLIENT
LibraryFindClient(
    _In_ PLIBRARY_MODULE Library,
    _In_ PWDF_BIND_INFO BindInfo)
{
    PLIBRARY_CLIENT Client;

    FOR_EACH_ENTRY(Client, &Library->Driver.ClientList, LIBRARY_CLIENT, ListEntry)
    {
        if (Client->BindInfo == BindInfo)
            return Client;
    }

    LoaderError("%p is no client of %wZ\n", BindInfo, &Library->Driver.Service);
    return NULL;
}

BOOLEAN
LibraryRemoveClient(
    _Inout_ PLIBRARY_MODULE Library,
    _In_ PWDF_BIND_INFO BindInfo)
{
    PLIBRARY_CLIENT Client;

    LoaderLock(&Library->Driver.ClientLock);
    Client = LibraryFindClient(Library, BindInfo);
    if (Client)
        RemoveEntryList(&Client->ListEntry);
    LoaderUnlock(&Library->Driver.ClientLock);

    if (!Client)
        return FALSE;

    ClientFree(Client);
    LibraryLoseClient(Library);
    return TRUE;
}

static
BOOLEAN
LibraryHasClientImage(
    _In_ PLIBRARY_MODULE Library,
    _In_ PCUNICODE_STRING Image)
{
    PLIBRARY_CLIENT Client;
    BOOLEAN Found = FALSE;

    LoaderLock(&Library->Driver.ClientLock);
    FOR_EACH_ENTRY(Client, &Library->Driver.ClientList, LIBRARY_CLIENT, ListEntry)
    {
        Found = RtlEqualUnicodeString(&Client->Image, Image, TRUE);
        if (Found)
            break;
    }
    LoaderUnlock(&Library->Driver.ClientLock);

    return Found;
}

NTSTATUS
LibraryOfClient(
    _In_ PCUNICODE_STRING ClientService,
    _Outptr_ PLIBRARY_MODULE *Library)
{
    PLIBRARY_MODULE Candidate;
    UNICODE_STRING Image;
    NTSTATUS Status;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&Loader.Lock));

    Status = ServiceReadImageName(ClientService, &Image);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = STATUS_DRIVER_INTERNAL_ERROR;
    FOR_EACH_ENTRY(Candidate, &Loader.LibraryList, LIBRARY_MODULE, Driver.ListEntry)
    {
        if (LibraryHasClientImage(Candidate, &Image))
        {
            *Library = Candidate;
            Status = STATUS_SUCCESS;
            break;
        }
    }

    ExFreePoolWithTag(Image.Buffer, LOADER_TAG);
    return Status;
}
