/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AVStream filter factories
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "avstream.h"

#define KSAV_FACTORY_TAG 'aFsK'

static const GUID KspCameraCategory = { 0xE5323777, 0xF976, 0x4F5B, { 0x9B, 0x55, 0xB9, 0x46, 0x99, 0xC4, 0x6E, 0x44 } };

/* Create items and filters hold the factory; a driver deletes it by freeing its create items */
VOID
KspReleaseFactory(
    _In_ PKSAV_FACTORY Factory)
{
    LONG Users = InterlockedDecrement(&Factory->Users);
    PKSAV_INTERFACE Interface;

    PAGED_CODE();
    ASSERT(Users >= 0);
    if (Users != 0)
        return;

    ASSERT(KspOwnsMutex(&Factory->Object.Device->Mutex));
    KspUnlinkObject(&Factory->Object);
    while (!IsListEmpty(&Factory->Interfaces))
    {
        Interface = CONTAINING_RECORD(RemoveHeadList(&Factory->Interfaces), KSAV_INTERFACE, ListEntry);
        if (Interface->Enabled)
            KspSetInterfaceState(&Interface->Link, FALSE);
        RtlFreeUnicodeString(&Interface->Link);
        ExFreePoolWithTag(Interface, KSAV_FACTORY_TAG);
    }
    KspDeleteAvObject(&Factory->Object);
}

VOID
KspSetInterfaceState(
    _In_ PUNICODE_STRING Link,
    _In_ BOOLEAN Enable)
{
    NTSTATUS Status = IoSetDeviceInterfaceState(Link, Enable);

    if (!NT_SUCCESS(Status))
        DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "ks: interface %wZ was not switched %s (0x%08lx)\n", Link, Enable ? "on" : "off", Status);
}

static
VOID
NTAPI
KspFactoryItemFreed(
    _In_ PKSOBJECT_CREATE_ITEM CreateItem)
{
    KspReleaseFactory(KspFactory(CreateItem->Context));
}

VOID
KspDeleteFactory(
    _In_ PKSAV_FACTORY Factory)
{
    PKSAV_DEVICE Device = Factory->Object.Device;

    ASSERT(KspOwnsMutex(&Device->Mutex));
    KsFreeObjectCreateItemsByContext(Device->Header, &Factory->Public);
}

static
NTSTATUS
KspAddFactoryItem(
    _In_ PKSAV_FACTORY Factory,
    _In_ PCUNICODE_STRING Name,
    _In_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ ULONG Flags)
{
    KSOBJECT_CREATE_ITEM Item;
    NTSTATUS Status;

    Item.Create = KspCreateFilter;
    Item.Context = &Factory->Public;
    Item.ObjectClass = *Name;
    Item.SecurityDescriptor = SecurityDescriptor;
    Item.Flags = Flags;
    InterlockedIncrement(&Factory->Users);
    Status = KsAllocateObjectCreateItem(Factory->Object.Device->Header, &Item, TRUE, KspFactoryItemFreed);
    if (!NT_SUCCESS(Status))
        KspReleaseFactory(Factory);
    return Status;
}

NTSTATUS
NTAPI
KsFilterFactoryAddCreateItem(
    _In_ PKSFILTERFACTORY FilterFactory,
    _In_ PWSTR RefString,
    _In_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ ULONG CreateItemFlags)
{
    UNICODE_STRING Name;

    PAGED_CODE();
    RtlInitUnicodeString(&Name, RefString);
    return KspAddFactoryItem(KspFactory(FilterFactory), &Name, SecurityDescriptor, CreateItemFlags);
}

static
NTSTATUS
KspRegisterInterfaces(
    _In_ PKSAV_FACTORY Factory,
    _In_ PUNICODE_STRING Name)
{
    const KSFILTER_DESCRIPTOR *Descriptor = Factory->Public.FilterDescriptor;
    PKSAV_INTERFACE Interface;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < Descriptor->CategoriesCount; i++)
    {
        Interface = ExAllocatePoolWithTag(PagedPool, sizeof(*Interface), KSAV_FACTORY_TAG);
        if (Interface == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        Interface->Class = Descriptor->Categories[i];
        Status = IoRegisterDeviceInterface(Factory->Object.Device->Public.PhysicalDeviceObject, &Interface->Class, Name, &Interface->Link);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Interface, KSAV_FACTORY_TAG);
            return Status;
        }
        InsertTailList(&Factory->Interfaces, &Interface->ListEntry);
    }
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsCreateFilterFactory(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ const KSFILTER_DESCRIPTOR *Descriptor,
    _In_opt_ PWSTR RefString,
    _In_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ ULONG CreateItemFlags,
    _In_opt_ PFNKSFILTERFACTORYPOWER SleepCallback,
    _In_opt_ PFNKSFILTERFACTORYPOWER WakeCallback,
    _Out_opt_ PKSFILTERFACTORY *FilterFactory)
{
    const ULONG Known = KSCREATE_ITEM_SECURITYCHANGED | KSCREATE_ITEM_WILDCARD | KSCREATE_ITEM_NOPARAMETERS;
    PKSAV_DEVICE Device = KspDeviceFromObject(DeviceObject);
    UNICODE_STRING Name, GuidName = { 0 };
    PKSAV_FACTORY Factory;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Device != NULL);
    ASSERT(KspOwnsMutex(&Device->Mutex));
    ASSERT(Descriptor->PinDescriptorsCount == 0 || Descriptor->PinDescriptorSize >= sizeof(KSPIN_DESCRIPTOR_EX));
    ASSERT(Descriptor->NodeDescriptorsCount == 0 || Descriptor->NodeDescriptorSize >= sizeof(KSNODE_DESCRIPTOR));

    Factory = CONTAINING_RECORD(KspCreateAvObject(KsObjectTypeFilterFactory, sizeof(*Factory), &Device->Object, Device), KSAV_FACTORY, Object);
    if (Factory == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Factory->Public.FilterDescriptor = Descriptor;
    Factory->Public.Bag = &Factory->Object.Bag;
    Factory->Public.Context = Device->Public.Context;
    Factory->Users = 1;
    Factory->FreeOnStop = (CreateItemFlags & KSCREATE_ITEM_FREEONSTOP) != 0;
    Factory->Sleep = SleepCallback;
    Factory->Wake = WakeCallback;
    InitializeListHead(&Factory->Interfaces);
    KspLinkObject(&Factory->Object, &Device->Object.Children);

    Status = STATUS_SUCCESS;
    if (RefString != NULL)
        RtlInitUnicodeString(&Name, RefString);
    else
        Status = RtlStringFromGUID(Descriptor->ReferenceGuid != NULL ? Descriptor->ReferenceGuid : &KSNAME_Filter, &GuidName);
    if (RefString == NULL)
        Name = GuidName;
    if (NT_SUCCESS(Status))
        Status = KspRegisterInterfaces(Factory, &Name);
    if (NT_SUCCESS(Status))
        Status = KspAddFactoryItem(Factory, &Name, SecurityDescriptor, CreateItemFlags & Known);
    if (GuidName.Buffer != NULL)
        RtlFreeUnicodeString(&GuidName);

    if (NT_SUCCESS(Status) && FilterFactory != NULL)
        *FilterFactory = &Factory->Public;
    KspReleaseFactory(Factory);
    return Status;
}

NTSTATUS
KspSetInterfaces(
    _In_ PKSAV_FACTORY Factory,
    _In_ BOOLEAN Enable)
{
    NTSTATUS Status = STATUS_SUCCESS, Last;
    PKSAV_INTERFACE Interface;
    PLIST_ENTRY Current;

    PAGED_CODE();
    for (Current = Factory->Interfaces.Flink; Current != &Factory->Interfaces; Current = Current->Flink)
    {
        Interface = CONTAINING_RECORD(Current, KSAV_INTERFACE, ListEntry);
        if (Interface->Enabled == Enable)
            continue;
        Last = IoSetDeviceInterfaceState(&Interface->Link, Enable);
        if (NT_SUCCESS(Last))
            Interface->Enabled = Enable;
        else
            Status = Last;
    }
    return Status;
}

NTSTATUS
NTAPI
KsFilterFactorySetDeviceClassesState(
    _In_ PKSFILTERFACTORY FilterFactory,
    _In_ BOOLEAN NewState)
{
    return KspSetInterfaces(KspFactory(FilterFactory), NewState);
}

PUNICODE_STRING
NTAPI
KsFilterFactoryGetSymbolicLink(
    _In_ PKSFILTERFACTORY FilterFactory)
{
    PKSAV_FACTORY Factory = KspFactory(FilterFactory);

    PAGED_CODE();
    if (IsListEmpty(&Factory->Interfaces))
        return NULL;
    return &CONTAINING_RECORD(Factory->Interfaces.Flink, KSAV_INTERFACE, ListEntry)->Link;
}

/* Profiles describe cameras, so a factory has them only with an interface of that category */
static
NTSTATUS
KspCheckCamera(
    _In_ PKSAV_FACTORY Factory)
{
    PLIST_ENTRY Current;

    for (Current = Factory->Interfaces.Flink; Current != &Factory->Interfaces; Current = Current->Flink)
    {
        if (IsEqualGUID(&CONTAINING_RECORD(Current, KSAV_INTERFACE, ListEntry)->Class, &KspCameraCategory))
            return STATUS_SUCCESS;
    }
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS
NTAPI
KsInitializeDeviceProfile(
    _In_ PKSFILTERFACTORY FilterFactory)
{
    NTSTATUS Status = KspCheckCamera(KspFactory(FilterFactory));

    PAGED_CODE();
    /* TODO: the store of the camera profiles; a camera driver is told that there is none */
    return NT_SUCCESS(Status) ? STATUS_NOT_SUPPORTED : Status;
}

NTSTATUS
NTAPI
KsPublishDeviceProfile(
    _In_ PKSFILTERFACTORY FilterFactory,
    _In_ PKSDEVICE_PROFILE_INFO Profile)
{
    NTSTATUS Status = KspCheckCamera(KspFactory(FilterFactory));

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Profile);
    return NT_SUCCESS(Status) ? STATUS_INVALID_DEVICE_REQUEST : Status;
}

NTSTATUS
NTAPI
KsPersistDeviceProfile(
    _In_ PKSFILTERFACTORY FilterFactory)
{
    PAGED_CODE();
    ASSERT(KspObject(FilterFactory)->Type == KsObjectTypeFilterFactory);
    DBG_UNREFERENCED_PARAMETER(FilterFactory);
    return STATUS_INVALID_DEVICE_REQUEST;
}
