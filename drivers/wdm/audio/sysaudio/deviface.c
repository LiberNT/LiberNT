/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS Kernel Streaming
 * FILE:            drivers/wdm/audio/sysaudio/deviface.c
 * PURPOSE:         System Audio graph builder
 * PROGRAMMER:      Johannes Anderwald
 */

#include "sysaudio.h"

#define NDEBUG
#include <debug.h>

const GUID GUID_DEVICE_INTERFACE_ARRIVAL       = {0xCB3A4004L, 0x46F0, 0x11D0, {0xB0, 0x8F, 0x00, 0x60, 0x97, 0x13, 0x05, 0x3F}};
const GUID GUID_DEVICE_INTERFACE_REMOVAL       = {0xCB3A4005L, 0x46F0, 0x11D0, {0xB0, 0x8F, 0x00, 0x60, 0x97, 0x13, 0x05, 0x3F}};
const GUID GUID_TARGET_DEVICE_QUERY_REMOVE     = {0xCB3A4006L, 0x46F0, 0x11D0, {0xB0, 0x8F, 0x00, 0x60, 0x97, 0x13, 0x05, 0x3F}};
const GUID GUID_TARGET_DEVICE_REMOVE_CANCELLED = {0xCB3A4007L, 0x46F0, 0x11D0, {0xB0, 0x8F, 0x00, 0x60, 0x97, 0x13, 0x05, 0x3F}};
const GUID GUID_TARGET_DEVICE_REMOVE_COMPLETE  = {0xCB3A4008L, 0x46F0, 0x11D0, {0xB0, 0x8F, 0x00, 0x60, 0x97, 0x13, 0x05, 0x3F}};
const GUID KS_CATEGORY_AUDIO                   = {0x6994AD04L, 0x93EF, 0x11D0, {0xA3, 0xCC, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96}};
const GUID KS_CATEGORY_TOPOLOGY                = {0xDDA54A40, 0x1E4C, 0x11D1, {0xA0, 0x50, 0x40, 0x57, 0x05, 0xC1, 0x00, 0x00}};
const GUID DMOCATEGORY_ACOUSTIC_ECHO_CANCEL    = {0xBF963D80L, 0xC559, 0x11D0, {0x8A, 0x2B, 0x00, 0xA0, 0xC9, 0x25, 0x5A, 0xC1}};

NTSTATUS
OpenDevice(
    IN PUNICODE_STRING DeviceName,
    IN PHANDLE HandleOut,
    IN PFILE_OBJECT * FileObjectOut)
{
    NTSTATUS Status;
    HANDLE NodeHandle;
    PFILE_OBJECT FileObject;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;

    InitializeObjectAttributes(&ObjectAttributes, DeviceName, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);

    Status = ZwCreateFile(&NodeHandle,
                          GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE,
                          &ObjectAttributes,
                          &IoStatusBlock,
                          NULL,
                          0,
                          0,
                          FILE_OPEN,
                          FILE_SYNCHRONOUS_IO_NONALERT,
                          NULL,
                          0);


    if (!NT_SUCCESS(Status))
    {
        DPRINT("ZwCreateFile failed with %x %S\n", Status, DeviceName->Buffer);
        return Status;
    }

    Status = ObReferenceObjectByHandle(NodeHandle, GENERIC_READ | GENERIC_WRITE, *IoFileObjectType, KernelMode, (PVOID*)&FileObject, NULL);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(NodeHandle);
        DPRINT("ObReferenceObjectByHandle failed with %x\n", Status);
        return Status;
    }

    *HandleOut = NodeHandle;
    *FileObjectOut = FileObject;
    return Status;
}

PFILE_OBJECT
ReferenceAudioDeviceFile(
    IN PKSAUDIO_DEVICE_ENTRY Entry)
{
    PSYSAUDIODEVEXT DeviceExtension = (PSYSAUDIODEVEXT)Entry->DeviceObject->DeviceExtension;
    PFILE_OBJECT FileObject;
    KIRQL OldIrql;

    KeAcquireSpinLock(&DeviceExtension->Lock, &OldIrql);
    FileObject = Entry->FileObject;
    ASSERT((FileObject == NULL) == (Entry->Handle == NULL));
    if (FileObject)
        ObReferenceObject(FileObject);
    KeReleaseSpinLock(&DeviceExtension->Lock, OldIrql);

    return FileObject;
}

static
VOID
SetAudioDeviceFile(
    IN PSYSAUDIODEVEXT DeviceExtension,
    IN PKSAUDIO_DEVICE_ENTRY Entry,
    IN HANDLE Handle,
    IN PFILE_OBJECT FileObject)
{
    KIRQL OldIrql;

    ASSERT(Handle != NULL && FileObject != NULL);

    KeAcquireSpinLock(&DeviceExtension->Lock, &OldIrql);
    ASSERT(Entry->FileObject == NULL && Entry->Handle == NULL);
    Entry->Handle = Handle;
    Entry->FileObject = FileObject;
    KeReleaseSpinLock(&DeviceExtension->Lock, OldIrql);
}

/* Above PASSIVE_LEVEL the file object would go later, from a worker, after the PnP manager looked for open handles */
VOID
CloseAudioDevice(
    IN PSYSAUDIODEVEXT DeviceExtension,
    IN PKSAUDIO_DEVICE_ENTRY Entry)
{
    PFILE_OBJECT FileObject;
    HANDLE Handle;
    KIRQL OldIrql;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(DeviceExtension->DeviceStateLock.OwnerThread == KeGetCurrentThread());

    KeAcquireSpinLock(&DeviceExtension->Lock, &OldIrql);
    FileObject = Entry->FileObject;
    Handle = Entry->Handle;
    Entry->FileObject = NULL;
    Entry->Handle = NULL;
    KeReleaseSpinLock(&DeviceExtension->Lock, OldIrql);

    ASSERT((FileObject == NULL) == (Handle == NULL));
    if (FileObject)
        ObDereferenceObject(FileObject);
    if (Handle)
        ZwClose(Handle);
}

static
NTSTATUS
NTAPI
AudioDeviceTargetChangeCallback(
    IN PVOID NotificationStructure,
    IN PVOID Context);

static
VOID
RegisterAudioDeviceTarget(
    IN PKSAUDIO_DEVICE_ENTRY Entry,
    IN PFILE_OBJECT FileObject)
{
    PSYSAUDIODEVEXT DeviceExtension = (PSYSAUDIODEVEXT)Entry->DeviceObject->DeviceExtension;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(DeviceExtension->DeviceStateLock.OwnerThread == KeGetCurrentThread());
    ASSERT(Entry->TargetNotification == NULL);

    Status = IoRegisterPlugPlayNotification(EventCategoryTargetDeviceChange,
                                            0,
                                            FileObject,
                                            Entry->DeviceObject->DriverObject,
                                            AudioDeviceTargetChangeCallback,
                                            Entry,
                                            &Entry->TargetNotification);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("SYSAUDIO: no removal notification for %wZ: %x\n", &Entry->DeviceName, Status);
        Entry->TargetNotification = NULL;
    }
}

/* The PnP manager removes the audio device only once every handle on it is closed (GUID_TARGET_DEVICE_QUERY_REMOVE) */
static
NTSTATUS
NTAPI
AudioDeviceTargetChangeCallback(
    IN PVOID NotificationStructure,
    IN PVOID Context)
{
    PTARGET_DEVICE_REMOVAL_NOTIFICATION Event = (PTARGET_DEVICE_REMOVAL_NOTIFICATION)NotificationStructure;
    PKSAUDIO_DEVICE_ENTRY Entry = (PKSAUDIO_DEVICE_ENTRY)Context;
    PSYSAUDIODEVEXT DeviceExtension;
    PVOID Previous = NULL;
    PFILE_OBJECT FileObject;
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Entry != NULL && Entry->DeviceObject != NULL);

    DeviceExtension = (PSYSAUDIODEVEXT)Entry->DeviceObject->DeviceExtension;

    KeWaitForSingleObject(&DeviceExtension->DeviceStateLock, Executive, KernelMode, FALSE, NULL);

    if (!Entry->Removed && Entry->TargetNotification != NULL)
    {
        if (IsEqualGUIDAligned(&Event->Event, &GUID_TARGET_DEVICE_QUERY_REMOVE))
        {
            DPRINT("SYSAUDIO: closing %wZ for its removal\n", &Entry->DeviceName);
            CloseAudioDevice(DeviceExtension, Entry);
        }
        else if (IsEqualGUIDAligned(&Event->Event, &GUID_TARGET_DEVICE_REMOVE_CANCELLED))
        {
            /* The registration that delivered the cancel watches a closed file object: a new one replaces it */
            if (Entry->FileObject == NULL)
            {
                Status = OpenDevice(&Entry->DeviceName, &Handle, &FileObject);
                if (NT_SUCCESS(Status))
                {
                    SetAudioDeviceFile(DeviceExtension, Entry, Handle, FileObject);
                    Previous = Entry->TargetNotification;
                    Entry->TargetNotification = NULL;
                    RegisterAudioDeviceTarget(Entry, FileObject);
                }
                else
                {
                    DPRINT1("SYSAUDIO: failed to reopen %wZ: %x\n", &Entry->DeviceName, Status);
                }
            }
        }
        else if (IsEqualGUIDAligned(&Event->Event, &GUID_TARGET_DEVICE_REMOVE_COMPLETE))
        {
            CloseAudioDevice(DeviceExtension, Entry);
            Previous = Entry->TargetNotification;
            Entry->TargetNotification = NULL;
        }
    }

    KeReleaseMutex(&DeviceExtension->DeviceStateLock, FALSE);

    if (Previous)
        IoUnregisterPlugPlayNotification(Previous);

    return STATUS_SUCCESS;
}

NTSTATUS
InsertAudioDevice(
    IN PDEVICE_OBJECT DeviceObject,
    IN PUNICODE_STRING DeviceName)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PSYSAUDIODEVEXT DeviceExtension;
    PKSAUDIO_DEVICE_ENTRY DeviceEntry = NULL;

    /* a new device has arrived */
    DeviceEntry = AllocateItem(NonPagedPool, sizeof(KSAUDIO_DEVICE_ENTRY));
    if (!DeviceEntry)
    {
        /* no memory */
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    /* initialize audio device entry */
    RtlZeroMemory(DeviceEntry, sizeof(KSAUDIO_DEVICE_ENTRY));
    DeviceEntry->DeviceObject = DeviceObject;

    /* set device name */
    DeviceEntry->DeviceName.Length = 0;
    DeviceEntry->DeviceName.MaximumLength = DeviceName->MaximumLength + 10 * sizeof(WCHAR);

    DeviceEntry->DeviceName.Buffer = AllocateItem(NonPagedPool, DeviceEntry->DeviceName.MaximumLength);

    if (!DeviceEntry->DeviceName.Buffer)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto cleanup;
    }

    /* open device */
    Status = OpenDevice(DeviceName, &DeviceEntry->Handle, &DeviceEntry->FileObject);
    if (NT_SUCCESS(Status))
    {
        /* copy device name */
        RtlAppendUnicodeStringToString(&DeviceEntry->DeviceName, DeviceName);
        DPRINT("SYSAUDIO: opened audio interface %wZ\n", DeviceName);
    }
    else
    {
        /* the device name needs to be prefixed */
        RtlAppendUnicodeToString(&DeviceEntry->DeviceName, L"\\??\\");
        RtlAppendUnicodeStringToString(&DeviceEntry->DeviceName, DeviceName);

        /* open device */
        Status = OpenDevice(&DeviceEntry->DeviceName, &DeviceEntry->Handle, &DeviceEntry->FileObject);
        DPRINT("SYSAUDIO: prefixed open %wZ status %x\n",
                &DeviceEntry->DeviceName,
                Status);
    }

    if (!NT_SUCCESS(Status))
    {
        DPRINT1("SYSAUDIO: failed to open audio interface %wZ: %x\n", DeviceName, Status);
        goto cleanup;
    }

    /* fetch device extension */
    DeviceExtension = (PSYSAUDIODEVEXT)DeviceObject->DeviceExtension;

    KeWaitForSingleObject(&DeviceExtension->DeviceStateLock, Executive, KernelMode, FALSE, NULL);
    RegisterAudioDeviceTarget(DeviceEntry, DeviceEntry->FileObject);
    /* insert new audio device */
    ExInterlockedInsertTailList(&DeviceExtension->KsAudioDeviceList, &DeviceEntry->Entry, &DeviceExtension->Lock);
    InterlockedIncrement((PLONG)&DeviceExtension->NumberOfKsAudioDevices);
    KeReleaseMutex(&DeviceExtension->DeviceStateLock, FALSE);

    DPRINT("Successfully opened audio device %u Device %S\n", DeviceExtension->NumberOfKsAudioDevices, DeviceEntry->DeviceName.Buffer);
    return Status;

cleanup:
    if (DeviceEntry)
    {
        if (DeviceEntry->DeviceName.Buffer)
            FreeItem(DeviceEntry->DeviceName.Buffer);

        FreeItem(DeviceEntry);
    }

    return Status;

}


static
BOOLEAN
IsAudioDeviceName(
    IN PUNICODE_STRING EntryName,
    IN PUNICODE_STRING DeviceName)
{
    UNICODE_STRING Name = *EntryName;
    UNICODE_STRING Prefix = RTL_CONSTANT_STRING(L"\\??\\");

    if (RtlEqualUnicodeString(&Name, DeviceName, TRUE))
        return TRUE;
    if (Name.Length <= Prefix.Length)
        return FALSE;
    Name.Length = Prefix.Length;
    if (!RtlEqualUnicodeString(&Name, &Prefix, TRUE))
        return FALSE;
    Name.Buffer += Prefix.Length / sizeof(WCHAR);
    Name.Length = EntryName->Length - Prefix.Length;
    Name.MaximumLength = Name.Length;
    return RtlEqualUnicodeString(&Name, DeviceName, TRUE);
}

static
VOID
RemoveAudioDevice(
    IN PDEVICE_OBJECT DeviceObject,
    IN PUNICODE_STRING DeviceName)
{
    PSYSAUDIODEVEXT DeviceExtension = (PSYSAUDIODEVEXT)DeviceObject->DeviceExtension;
    PKSAUDIO_DEVICE_ENTRY DeviceEntry = NULL;
    PVOID Notification = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    PAGED_CODE();

    KeWaitForSingleObject(&DeviceExtension->DeviceStateLock, Executive, KernelMode, FALSE, NULL);

    KeAcquireSpinLock(&DeviceExtension->Lock, &OldIrql);
    for (Entry = DeviceExtension->KsAudioDeviceList.Flink; Entry != &DeviceExtension->KsAudioDeviceList; Entry = Entry->Flink)
    {
        PKSAUDIO_DEVICE_ENTRY Current = CONTAINING_RECORD(Entry, KSAUDIO_DEVICE_ENTRY, Entry);

        if (IsAudioDeviceName(&Current->DeviceName, DeviceName))
        {
            DeviceEntry = Current;
            RemoveEntryList(&DeviceEntry->Entry);
            InsertTailList(&DeviceExtension->RemovedKsAudioDeviceList, &DeviceEntry->Entry);
            InterlockedDecrement((PLONG)&DeviceExtension->NumberOfKsAudioDevices);
            ASSERT(!DeviceEntry->Removed);
            DeviceEntry->Removed = TRUE;
            break;
        }
    }
    KeReleaseSpinLock(&DeviceExtension->Lock, OldIrql);

    if (DeviceEntry)
    {
        CloseAudioDevice(DeviceExtension, DeviceEntry);
        Notification = DeviceEntry->TargetNotification;
        DeviceEntry->TargetNotification = NULL;
    }

    KeReleaseMutex(&DeviceExtension->DeviceStateLock, FALSE);

    /* A callback still running on the entry sees it removed and leaves it alone */
    if (Notification)
        IoUnregisterPlugPlayNotificationEx(Notification);
}

NTSTATUS
NTAPI
DeviceInterfaceChangeCallback(
    IN PVOID NotificationStructure,
    IN PVOID Context)
{
    DEVICE_INTERFACE_CHANGE_NOTIFICATION * Event;
    NTSTATUS Status = STATUS_SUCCESS;
    PDEVICE_OBJECT DeviceObject = (PDEVICE_OBJECT)Context;

    Event = (DEVICE_INTERFACE_CHANGE_NOTIFICATION*)NotificationStructure;

    if (IsEqualGUIDAligned(&Event->Event,
                           &GUID_DEVICE_INTERFACE_ARRIVAL))
    {
        DPRINT("SYSAUDIO: interface arrival %wZ\n", Event->SymbolicLinkName);
        Status = InsertAudioDevice(DeviceObject, Event->SymbolicLinkName);
        if (!NT_SUCCESS(Status))
            DPRINT1("SYSAUDIO: failed to insert audio interface %wZ: %x\n", Event->SymbolicLinkName, Status);
        return Status;
    }
    else
    {
        if (IsEqualGUIDAligned(&Event->Event, &GUID_DEVICE_INTERFACE_REMOVAL))
            RemoveAudioDevice(DeviceObject, Event->SymbolicLinkName);
        return STATUS_SUCCESS;
    }


}

NTSTATUS
SysAudioRegisterNotifications(
    IN PDRIVER_OBJECT  DriverObject,
    IN PDEVICE_OBJECT DeviceObject)
{
    NTSTATUS Status;
    PSYSAUDIODEVEXT DeviceExtension;

    DeviceExtension = (PSYSAUDIODEVEXT)DeviceObject->DeviceExtension;

    Status = IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,
                                            PNPNOTIFY_DEVICE_INTERFACE_INCLUDE_EXISTING_INTERFACES,
                                            (PVOID)&KS_CATEGORY_AUDIO,
                                            DriverObject,
                                            DeviceInterfaceChangeCallback,
                                            (PVOID)DeviceObject,
                                            (PVOID*)&DeviceExtension->KsAudioNotificationEntry);

    if (!NT_SUCCESS(Status))
    {
        DPRINT("IoRegisterPlugPlayNotification failed with %x\n", Status);
    }

    Status = IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,
                                            PNPNOTIFY_DEVICE_INTERFACE_INCLUDE_EXISTING_INTERFACES,
                                            (PVOID)&DMOCATEGORY_ACOUSTIC_ECHO_CANCEL,
                                            DriverObject,
                                            DeviceInterfaceChangeCallback,
                                            (PVOID)DeviceObject,
                                            (PVOID*)&DeviceExtension->EchoCancelNotificationEntry);

    if (!NT_SUCCESS(Status))
    {
        /* ignore failure for now */
        DPRINT("IoRegisterPlugPlayNotification failed for DMOCATEGORY_ACOUSTIC_ECHO_CANCEL\n", Status);
    }

    return STATUS_SUCCESS;
}



NTSTATUS
SysAudioRegisterDeviceInterfaces(
    IN PDEVICE_OBJECT DeviceObject)
{
    NTSTATUS Status;
    UNICODE_STRING SymbolicLink;

    Status = IoRegisterDeviceInterface(DeviceObject, &KSCATEGORY_PREFERRED_MIDIOUT_DEVICE, NULL, &SymbolicLink);
    if (NT_SUCCESS(Status))
    {
        if (!NT_SUCCESS(IoSetDeviceInterfaceState(&SymbolicLink, TRUE)))
            DPRINT1("IoSetDeviceInterfaceState(%wZ) failed\n", &SymbolicLink);
        RtlFreeUnicodeString(&SymbolicLink);
    }
    else
    {
        DPRINT("Failed to register KSCATEGORY_PREFERRED_MIDIOUT_DEVICE interface Status %x\n", Status);
        return Status;
    }

    Status = IoRegisterDeviceInterface(DeviceObject, &KSCATEGORY_PREFERRED_WAVEIN_DEVICE, NULL, &SymbolicLink);
    if (NT_SUCCESS(Status))
    {
        if (!NT_SUCCESS(IoSetDeviceInterfaceState(&SymbolicLink, TRUE)))
            DPRINT1("IoSetDeviceInterfaceState(%wZ) failed\n", &SymbolicLink);
        RtlFreeUnicodeString(&SymbolicLink);
    }
    else
    {
        DPRINT("Failed to register KSCATEGORY_PREFERRED_WAVEIN_DEVICE interface Status %x\n", Status);
        return Status;
    }

    Status = IoRegisterDeviceInterface(DeviceObject, &KSCATEGORY_PREFERRED_WAVEOUT_DEVICE, NULL, &SymbolicLink);
    if (NT_SUCCESS(Status))
    {
        if (!NT_SUCCESS(IoSetDeviceInterfaceState(&SymbolicLink, TRUE)))
            DPRINT1("IoSetDeviceInterfaceState(%wZ) failed\n", &SymbolicLink);
        RtlFreeUnicodeString(&SymbolicLink);
    }
    else
    {
        DPRINT("Failed to register KSCATEGORY_PREFERRED_WAVEOUT_DEVICE interface Status %x\n", Status);
    }

    Status = IoRegisterDeviceInterface(DeviceObject, &KSCATEGORY_SYSAUDIO, NULL, &SymbolicLink);
    if (NT_SUCCESS(Status))
    {
        if (!NT_SUCCESS(IoSetDeviceInterfaceState(&SymbolicLink, TRUE)))
            DPRINT1("IoSetDeviceInterfaceState(%wZ) failed\n", &SymbolicLink);
        RtlFreeUnicodeString(&SymbolicLink);
    }
    else
    {
        DPRINT("Failed to register KSCATEGORY_SYSAUDIO interface Status %x\n", Status);
    }

    return Status;
}
