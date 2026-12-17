/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS Kernel Streaming
 * FILE:            drivers/wdm/audio/legacy/wdmaud/mmixer.c
 * PURPOSE:         WDM Legacy Mixer
 * PROGRAMMER:      Johannes Anderwald
 */

#include "wdmaud.h"

#include <mmixer.h>

#define NDEBUG
#include <debug.h>

PVOID Alloc(ULONG NumBytes);
MIXER_STATUS Close(HANDLE hDevice);
VOID Free(PVOID Block);
VOID Copy(PVOID Src, PVOID Dst, ULONG NumBytes);
MIXER_STATUS Open(IN LPWSTR DevicePath, OUT PHANDLE hDevice);
MIXER_STATUS Control(IN HANDLE hMixer, IN ULONG dwIoControlCode, IN PVOID lpInBuffer, IN ULONG nInBufferSize, OUT PVOID lpOutBuffer, ULONG nOutBufferSize, PULONG lpBytesReturned);
MIXER_STATUS Enum(IN  PVOID EnumContext, IN  ULONG DeviceIndex, OUT LPWSTR * DeviceName, OUT PHANDLE OutHandle, OUT PHANDLE OutKey);
MIXER_STATUS OpenKey(IN HANDLE hKey, IN LPWSTR SubKey, IN ULONG DesiredAccess, OUT PHANDLE OutKey);
MIXER_STATUS CloseKey(IN HANDLE hKey);
MIXER_STATUS QueryKeyValue(IN HANDLE hKey, IN LPWSTR KeyName, OUT PVOID * ResultBuffer, OUT PULONG ResultLength, OUT PULONG KeyType);
PVOID AllocEventData(IN ULONG ExtraSize);
VOID FreeEventData(IN PVOID EventData);

MIXER_CONTEXT MixerContext =
{
    sizeof(MIXER_CONTEXT),
    NULL,
    Alloc,
    Control,
    Free,
    Open,
    Close,
    Copy,
    OpenKey,
    QueryKeyValue,
    CloseKey,
    AllocEventData,
    FreeEventData
};

GUID CategoryGuid = {STATIC_KSCATEGORY_AUDIO};

/* The library's handle to a filter names it: a handle kept open would keep the filter's device from being removed */
typedef struct _WDMAUD_FILTER
{
    LIST_ENTRY Entry;
    LONG References;
    UNICODE_STRING Name;
} WDMAUD_FILTER, *PWDMAUD_FILTER;

/* More than any control of a mixer needs */
#define MAX_MIXER_ARRAY 0x10000

/* The library calls the clients that opened a mixer, without a lock of its own */
static KMUTEX MixerLock;

static LIST_ENTRY FilterList = { &FilterList, &FilterList };
static KSPIN_LOCK FilterLock;

static
VOID
ReleaseFilter(
    IN PWDMAUD_FILTER Filter)
{
    LONG References = InterlockedDecrement(&Filter->References);

    ASSERT(References >= 0);
    if (References == 0)
        FreeItem(Filter);
}

/* A handle the library got from Enum is one of the filters; any other is a pin handle */
static
PWDMAUD_FILTER
ReferenceFilter(
    IN HANDLE hDevice)
{
    PWDMAUD_FILTER Filter = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FilterLock, &OldIrql);
    for (Entry = FilterList.Flink; Entry != &FilterList; Entry = Entry->Flink)
    {
        if ((HANDLE)CONTAINING_RECORD(Entry, WDMAUD_FILTER, Entry) == hDevice)
        {
            Filter = CONTAINING_RECORD(Entry, WDMAUD_FILTER, Entry);
            ASSERT(Filter->References > 0);
            InterlockedIncrement(&Filter->References);
            break;
        }
    }
    KeReleaseSpinLock(&FilterLock, OldIrql);

    return Filter;
}

static
NTSTATUS
OpenFilter(
    IN PWDMAUD_FILTER Filter,
    OUT PHANDLE Handle,
    OUT PFILE_OBJECT *FileObject)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    NTSTATUS Status;

    PAGED_CODE();

    InitializeObjectAttributes(&ObjectAttributes, &Filter->Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(Handle, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &ObjectAttributes, &IoStatusBlock, NULL, 0, 0,
                          FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObReferenceObjectByHandle(*Handle, GENERIC_READ | GENERIC_WRITE, *IoFileObjectType, KernelMode, (PVOID*)FileObject, NULL);
    if (!NT_SUCCESS(Status))
        ZwClose(*Handle);
    return Status;
}

static
VOID
CloseFilter(
    IN HANDLE Handle,
    IN PFILE_OBJECT FileObject)
{
    ObDereferenceObject(FileObject);
    ZwClose(Handle);
}

static
NTSTATUS
CreateFilter(
    IN LPWSTR DeviceName,
    OUT PWDMAUD_FILTER *Result)
{
    PWDMAUD_FILTER Filter;
    PFILE_OBJECT FileObject;
    HANDLE Handle;
    SIZE_T Length;
    NTSTATUS Status;

    Length = wcslen(DeviceName) * sizeof(WCHAR);
    if (Length > MAXUSHORT - sizeof(WCHAR))
        return STATUS_NAME_TOO_LONG;

    Filter = AllocateItem(NonPagedPool, sizeof(WDMAUD_FILTER) + Length + sizeof(WCHAR));
    if (!Filter)
        return STATUS_INSUFFICIENT_RESOURCES;

    Filter->References = 1;
    Filter->Name.Buffer = (PWCHAR)(Filter + 1);
    Filter->Name.Length = (USHORT)Length;
    Filter->Name.MaximumLength = (USHORT)(Length + sizeof(WCHAR));
    RtlCopyMemory(Filter->Name.Buffer, DeviceName, Length + sizeof(WCHAR));

    /* A filter that does not open now is left out, as before */
    Status = OpenFilter(Filter, &Handle, &FileObject);
    if (!NT_SUCCESS(Status))
    {
        FreeItem(Filter);
        return Status;
    }
    CloseFilter(Handle, FileObject);

    ExInterlockedInsertTailList(&FilterList, &Filter->Entry, &FilterLock);
    *Result = Filter;
    return STATUS_SUCCESS;
}

MIXER_STATUS
QueryKeyValue(
    IN HANDLE hKey,
    IN LPWSTR lpKeyName,
    OUT PVOID * ResultBuffer,
    OUT PULONG ResultLength,
    OUT PULONG KeyType)
{
    NTSTATUS Status;
    UNICODE_STRING KeyName;
    ULONG Length;
    PKEY_VALUE_PARTIAL_INFORMATION PartialInformation;

    /* initialize key name */
    RtlInitUnicodeString(&KeyName, lpKeyName);

    /* now query MatchingDeviceId key */
    Status = ZwQueryValueKey(hKey, &KeyName, KeyValuePartialInformation, NULL, 0, &Length);

    /* check for success */
    if (Status != STATUS_BUFFER_TOO_SMALL)
        return MM_STATUS_UNSUCCESSFUL;

    /* allocate a buffer for key data */
    PartialInformation = AllocateItem(NonPagedPool, Length);

    if (!PartialInformation)
        return MM_STATUS_NO_MEMORY;


    /* now query MatchingDeviceId key */
    Status = ZwQueryValueKey(hKey, &KeyName, KeyValuePartialInformation, PartialInformation, Length, &Length);

    /* check for success */
    if (!NT_SUCCESS(Status))
    {
        FreeItem(PartialInformation);
        return MM_STATUS_UNSUCCESSFUL;
    }

    if (KeyType)
    {
        /* return key type */
        *KeyType = PartialInformation->Type;
    }

    if (ResultLength)
    {
        /* return data length */
        *ResultLength = PartialInformation->DataLength;
    }

    *ResultBuffer = AllocateItem(NonPagedPool, PartialInformation->DataLength);
    if (!*ResultBuffer)
    {
        /* not enough memory */
        FreeItem(PartialInformation);
        return MM_STATUS_NO_MEMORY;
    }

    /* copy key value */
    RtlMoveMemory(*ResultBuffer, PartialInformation->Data, PartialInformation->DataLength);

    /* free key info */
    FreeItem(PartialInformation);

    return MM_STATUS_SUCCESS;
}

MIXER_STATUS
OpenKey(
    IN HANDLE hKey,
    IN LPWSTR lpSubKeyName,
    IN ULONG DesiredAccess,
    OUT PHANDLE OutKey)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING SubKeyName;
    NTSTATUS Status;

    /* initialize sub key name */
    RtlInitUnicodeString(&SubKeyName, lpSubKeyName);

    /* initialize key attributes */
    InitializeObjectAttributes(&ObjectAttributes, &SubKeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE | OBJ_OPENIF, hKey, NULL);

    /* open the key */
    Status = ZwOpenKey(OutKey, DesiredAccess, &ObjectAttributes);

    if (NT_SUCCESS(Status))
        return MM_STATUS_SUCCESS;
    else
        return MM_STATUS_UNSUCCESSFUL;
}

MIXER_STATUS
CloseKey(
    IN HANDLE hKey)
{
    if (ZwClose(hKey) == STATUS_SUCCESS)
        return MM_STATUS_SUCCESS;
    else
        return MM_STATUS_UNSUCCESSFUL;
}


PVOID Alloc(ULONG NumBytes)
{
    return AllocateItem(NonPagedPool, NumBytes);
}

MIXER_STATUS
Close(HANDLE hDevice)
{
    PWDMAUD_FILTER Filter = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FilterLock, &OldIrql);
    for (Entry = FilterList.Flink; Entry != &FilterList; Entry = Entry->Flink)
    {
        if ((HANDLE)CONTAINING_RECORD(Entry, WDMAUD_FILTER, Entry) == hDevice)
        {
            Filter = CONTAINING_RECORD(Entry, WDMAUD_FILTER, Entry);
            RemoveEntryList(&Filter->Entry);
            break;
        }
    }
    KeReleaseSpinLock(&FilterLock, OldIrql);

    if (Filter)
    {
        /* A request still running on the filter keeps it until it is done */
        ReleaseFilter(Filter);
        return MM_STATUS_SUCCESS;
    }

    if (ZwClose(hDevice) == STATUS_SUCCESS)
        return MM_STATUS_SUCCESS;
    else
        return MM_STATUS_UNSUCCESSFUL;
}

VOID
Free(PVOID Block)
{
    FreeItem(Block);
}

VOID
Copy(PVOID Src, PVOID Dst, ULONG NumBytes)
{
    RtlMoveMemory(Src, Dst, NumBytes);
}

MIXER_STATUS
Open(
    IN LPWSTR DevicePath,
    OUT PHANDLE hDevice)
{
    if (WdmAudOpenSysAudioDevice(DevicePath, hDevice) == STATUS_SUCCESS)
        return MM_STATUS_SUCCESS;
    else
        return MM_STATUS_UNSUCCESSFUL;
}

MIXER_STATUS
Control(
    IN HANDLE hMixer,
    IN ULONG dwIoControlCode,
    IN PVOID lpInBuffer,
    IN ULONG nInBufferSize,
    OUT PVOID lpOutBuffer,
    ULONG nOutBufferSize,
    PULONG lpBytesReturned)
{
    NTSTATUS Status;
    PFILE_OBJECT FileObject;
    PWDMAUD_FILTER Filter;
    HANDLE Handle = NULL;

    Filter = ReferenceFilter(hMixer);
    if (Filter)
    {
        Status = OpenFilter(Filter, &Handle, &FileObject);
        ReleaseFilter(Filter);
        if (!NT_SUCCESS(Status))
        {
            DPRINT("failed to open filter %p with %lx\n", hMixer, Status);
            return MM_STATUS_UNSUCCESSFUL;
        }
    }
    else
    {
        /* get file object */
        Status = ObReferenceObjectByHandle(hMixer, GENERIC_READ | GENERIC_WRITE, *IoFileObjectType, KernelMode, (PVOID*)&FileObject, NULL);
        if (!NT_SUCCESS(Status))
        {
            DPRINT("failed to reference %p with %lx\n", hMixer, Status);
            return MM_STATUS_UNSUCCESSFUL;
        }
    }

    /* perform request */
    Status = KsSynchronousIoControlDevice(FileObject, KernelMode, dwIoControlCode, lpInBuffer, nInBufferSize, lpOutBuffer, nOutBufferSize, lpBytesReturned);

    /* release object reference */
    if (Handle)
        CloseFilter(Handle, FileObject);
    else
        ObDereferenceObject(FileObject);

    if (Status == STATUS_MORE_ENTRIES || Status == STATUS_BUFFER_OVERFLOW || Status == STATUS_BUFFER_TOO_SMALL)
    {
        /* more data is available */
        return MM_STATUS_MORE_ENTRIES;
    }
    else if (Status == STATUS_SUCCESS)
    {
        /* operation succeeded */
        return MM_STATUS_SUCCESS;
    }
    else
    {
        DPRINT("Failed with %lx\n", Status);
        return MM_STATUS_UNSUCCESSFUL;
    }
}

MIXER_STATUS
Enum(
    IN  PVOID EnumContext,
    IN  ULONG DeviceIndex,
    OUT LPWSTR * DeviceName,
    OUT PHANDLE OutHandle,
    OUT PHANDLE OutKey)
{
    PDEVICE_OBJECT DeviceObject;
    ULONG DeviceCount;
    NTSTATUS Status;
    UNICODE_STRING KeyName;
    PWDMAUD_FILTER Filter;

    /* get enumeration context */
    DeviceObject = (PDEVICE_OBJECT)EnumContext;

    /* get device count */
    DeviceCount = GetSysAudioDeviceCount(DeviceObject);
    DPRINT("WDMAUD: Enum index %lu sysaudio count %lu\n",
            DeviceIndex,
            DeviceCount);

    if (DeviceIndex >= DeviceCount)
    {
        /* no more devices */
        return MM_STATUS_NO_MORE_DEVICES;
    }

    /* get device name */
    Status = GetSysAudioDevicePnpName(DeviceObject, DeviceIndex, DeviceName);

    if (!NT_SUCCESS(Status))
    {
        /* failed to retrieve device name */
        DPRINT1("WDMAUD: GetSysAudioDevicePnpName(%lu) failed %x\n",
                DeviceIndex,
                Status);
        return MM_STATUS_UNSUCCESSFUL;
    }

    DPRINT("WDMAUD: Enum device %lu name %S\n", DeviceIndex, *DeviceName);

    /* initialize key name */
    RtlInitUnicodeString(&KeyName, *DeviceName);

    /* open device interface key */
    Status = IoOpenDeviceInterfaceRegistryKey(&KeyName, GENERIC_READ | GENERIC_WRITE, OutKey);

    if (!NT_SUCCESS(Status))
    {
        *OutKey = NULL;
    }

#if 0
    if (!NT_SUCCESS(Status))
    {
        /* failed to open key */
        DPRINT("IoOpenDeviceInterfaceRegistryKey failed with %lx\n", Status);
        FreeItem(*DeviceName);
        return MM_STATUS_UNSUCCESSFUL;
    }
#endif

    Status = CreateFilter(*DeviceName, &Filter);
    if (!NT_SUCCESS(Status))
    {
        /* failed to open device */
        DPRINT1("WDMAUD: OpenDevice(%S) failed %x\n", *DeviceName, Status);
        return MM_STATUS_UNSUCCESSFUL;
    }
    *OutHandle = (HANDLE)Filter;

    return MM_STATUS_SUCCESS;
}

VOID
WdmAudInitializeMixerLock(VOID)
{
    KeInitializeMutex(&MixerLock, 0);
}

PVOID
AllocEventData(
    IN ULONG ExtraSize)
{
    PKSEVENTDATA Data = (PKSEVENTDATA)AllocateItem(NonPagedPool, sizeof(KSEVENTDATA) + ExtraSize);
    if (!Data)
        return NULL;

    Data->EventObject.Event = AllocateItem(NonPagedPool, sizeof(KEVENT));
    if (!Data->EventHandle.Event)
    {
        FreeItem(Data);
        return NULL;
    }

    KeInitializeEvent(Data->EventObject.Event, NotificationEvent, FALSE);

    Data->NotificationType = KSEVENTF_EVENT_HANDLE;
    return Data;
}

VOID
FreeEventData(IN PVOID EventData)
{
    PKSEVENTDATA Data = (PKSEVENTDATA)EventData;

    FreeItem(Data->EventHandle.Event);
    FreeItem(Data);
}

VOID
CALLBACK
EventCallback(
    IN PVOID MixerEventContext,
    IN HANDLE hMixer,
    IN ULONG NotificationType,
    IN ULONG Value)
{
    PWDMAUD_CLIENT ClientInfo;
    PEVENT_ENTRY Entry;
    KIRQL OldIrql;
    ULONG Index;

    /* get client context */
    ClientInfo = (PWDMAUD_CLIENT)MixerEventContext;

    KeAcquireSpinLock(ClientInfo->Lock, &OldIrql);

    /* now search for the mixer which originated the request */
    for(Index = 0; Index < ClientInfo->NumPins; Index++)
    {
        if (ClientInfo->hPins[Index].Handle == hMixer && ClientInfo->hPins[Index].Type == MIXER_DEVICE_TYPE)
        {
            if (ClientInfo->hPins[Index].NotifyEvent)
            {
                /* allocate event entry */
                Entry = AllocateItem(NonPagedPool, sizeof(EVENT_ENTRY));
                if (!Entry)
                {
                    /* no memory */
                    break;
                }

                /* setup event entry */
                Entry->NotificationType = NotificationType;
                Entry->Value = Value;
                Entry->hMixer = hMixer;

                /* insert entry */
                InsertTailList(&ClientInfo->MixerEventList, &Entry->Entry);

                /* now notify the client */
                KeSetEvent(ClientInfo->hPins[Index].NotifyEvent, 0, FALSE);
            }
            /* done */
            break;
        }
    }

    KeReleaseSpinLock(ClientInfo->Lock, OldIrql);
}


NTSTATUS
WdmAudMixerInitialize(
    IN PDEVICE_OBJECT DeviceObject)
{
    MIXER_STATUS Status;

    /* initialize the mixer library */
    Status = MMixerInitialize(&MixerContext, Enum, (PVOID)DeviceObject);

    if (Status != MM_STATUS_SUCCESS)
    {
        /* failed to initialize mmixer library */
        DPRINT("MMixerInitialize failed with %lx\n", Status);
    }

    return Status;
}

NTSTATUS
WdmAudMixerCapabilities(
    IN PDEVICE_OBJECT DeviceObject,
    IN  PWDMAUD_DEVICE_INFO DeviceInfo,
    IN  PWDMAUD_CLIENT ClientInfo,
    IN PWDMAUD_DEVICE_EXTENSION DeviceExtension)
{
    if (MMixerGetCapabilities(&MixerContext, DeviceInfo->DeviceIndex, &DeviceInfo->u.MixCaps) == MM_STATUS_SUCCESS)
        return STATUS_SUCCESS;

    return STATUS_INVALID_PARAMETER;
}

NTSTATUS
WdmAudControlOpenMixer(
    IN  PDEVICE_OBJECT DeviceObject,
    IN  PIRP Irp,
    IN  PWDMAUD_DEVICE_INFO DeviceInfo,
    IN  PWDMAUD_CLIENT ClientInfo)
{
    HANDLE hMixer;
    MIXER_STATUS MixerStatus;
    WDMAUD_HANDLE Mixer;
    PWDMAUD_HANDLE Handles;
    PWDMAUD_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;
    NTSTATUS Status;
    KIRQL OldIrql;
    PKEVENT EventObject = NULL;

    DPRINT("WdmAudControlOpenMixer\n");

    if (DeviceInfo->u.hNotifyEvent)
    {
        Status = ObReferenceObjectByHandle(DeviceInfo->u.hNotifyEvent, EVENT_MODIFY_STATE, *ExEventObjectType, UserMode, (LPVOID*)&EventObject, NULL);

        if (!NT_SUCCESS(Status))
        {
            DPRINT1("Invalid notify event passed %p from client %p\n", DeviceInfo->u.hNotifyEvent, ClientInfo);
            return SetIrpIoStatus(Irp, STATUS_UNSUCCESSFUL, 0);
        }
    }

    KeWaitForSingleObject(&MixerLock, Executive, KernelMode, FALSE, NULL);
    MixerStatus = MMixerOpen(&MixerContext, DeviceInfo->DeviceIndex, ClientInfo, EventCallback, &hMixer);
    KeReleaseMutex(&MixerLock, FALSE);

    if (MixerStatus != MM_STATUS_SUCCESS)
    {
        if (EventObject)
            ObDereferenceObject(EventObject);
        DPRINT1("Failed to open mixer\n");
        return SetIrpIoStatus(Irp, STATUS_UNSUCCESSFUL, 0);
    }

    RtlZeroMemory(&Mixer, sizeof(Mixer));
    Mixer.Handle = hMixer;
    Mixer.Type = MIXER_DEVICE_TYPE;
    Mixer.DeviceIndex = DeviceInfo->DeviceIndex;
    Mixer.NotifyEvent = EventObject;

    KeAcquireSpinLock(&DeviceExtension->Lock, &OldIrql);
    Handles = AllocateItem(NonPagedPool, sizeof(WDMAUD_HANDLE) * (ClientInfo->NumPins+1));

    if (Handles)
    {
        if (ClientInfo->NumPins)
        {
            RtlMoveMemory(Handles, ClientInfo->hPins, sizeof(WDMAUD_HANDLE) * ClientInfo->NumPins);
            FreeItem(ClientInfo->hPins);
        }

        ClientInfo->hPins = Handles;
        ClientInfo->hPins[ClientInfo->NumPins] = Mixer;
        ClientInfo->NumPins++;
        KeReleaseSpinLock(&DeviceExtension->Lock, OldIrql);
    }
    else
    {
        KeReleaseSpinLock(&DeviceExtension->Lock, OldIrql);
        WdmAudCloseMixer(ClientInfo, &Mixer);
        return SetIrpIoStatus(Irp, STATUS_UNSUCCESSFUL, sizeof(WDMAUD_DEVICE_INFO));
    }

    DeviceInfo->hDevice = hMixer;

    return SetIrpIoStatus(Irp, STATUS_SUCCESS, sizeof(WDMAUD_DEVICE_INFO));
}

BOOLEAN
WdmAudCloseMixer(
    IN PWDMAUD_CLIENT ClientInfo,
    IN PWDMAUD_HANDLE Mixer)
{
    BOOLEAN Closed = TRUE;

    KeWaitForSingleObject(&MixerLock, Executive, KernelMode, FALSE, NULL);
    if (MMixerClose(&MixerContext, Mixer->DeviceIndex, ClientInfo, EventCallback) != MM_STATUS_SUCCESS)
    {
        DPRINT1("Failed to close mixer %lu\n", Mixer->DeviceIndex);
        Closed = FALSE;
    }
    KeReleaseMutex(&MixerLock, FALSE);

    /* Dereference event */
    if (Mixer->NotifyEvent)
        ObDereferenceObject(Mixer->NotifyEvent);

    return Closed;
}

/* The mixer library gets a copy of the caller's array, because the array can change or go away at any time */
static
NTSTATUS
CaptureArray(
    IN PVOID UserArray,
    IN ULONGLONG Count,
    IN ULONG Size,
    IN BOOLEAN Write,
    OUT PVOID *Array,
    OUT PULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;

    *Array = NULL;
    *Length = 0;

    if (!Count || !Size)
        return STATUS_SUCCESS;

    if (Count > MAX_MIXER_ARRAY / Size)
        return STATUS_INVALID_PARAMETER;

    *Length = (ULONG)Count * Size;
    *Array = AllocateItem(PagedPool, *Length);
    if (!*Array)
        return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY
    {
        if (Write)
            ProbeForWrite(UserArray, *Length, sizeof(ULONG));
        else
            ProbeForRead(UserArray, *Length, sizeof(ULONG));
        RtlCopyMemory(*Array, UserArray, *Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        FreeItem(*Array);
        *Array = NULL;
    }

    return Status;
}

static
NTSTATUS
ReturnArray(
    OUT PVOID UserArray,
    IN PVOID Array,
    IN ULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        RtlCopyMemory(UserArray, Array, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

static
NTSTATUS
WdmAudControlDetails(
    IN PIRP Irp,
    IN PWDMAUD_DEVICE_INFO DeviceInfo,
    IN BOOLEAN Set)
{
    LPMIXERCONTROLDETAILS Details = &DeviceInfo->u.MixDetails;
    PVOID UserArray = Details->paDetails;
    MIXER_STATUS MixerStatus;
    NTSTATUS Status;
    ULONG Length;
    PVOID Array;

    /* clear hmixer type flag */
    DeviceInfo->Flags &= ~MIXER_OBJECTF_HMIXER;

    Status = CaptureArray(UserArray,
                          (ULONGLONG)max(Details->cChannels, 1) * max(Details->cMultipleItems, 1),
                          Details->cbDetails,
                          !Set,
                          &Array,
                          &Length);
    if (!NT_SUCCESS(Status))
        return SetIrpIoStatus(Irp, Status, 0);

    Details->paDetails = Array;
    if (Set)
    {
        /* the library notifies the other clients, which must not go away meanwhile */
        KeWaitForSingleObject(&MixerLock, Executive, KernelMode, FALSE, NULL);
        MixerStatus = MMixerSetControlDetails(&MixerContext, DeviceInfo->hDevice, DeviceInfo->DeviceIndex, DeviceInfo->Flags, Details);
        KeReleaseMutex(&MixerLock, FALSE);
    }
    else
    {
        MixerStatus = MMixerGetControlDetails(&MixerContext, DeviceInfo->hDevice, DeviceInfo->DeviceIndex, DeviceInfo->Flags, Details);
    }
    Details->paDetails = UserArray;

    if (MixerStatus != MM_STATUS_SUCCESS)
        Status = STATUS_UNSUCCESSFUL;
    else if (!Set && Array)
        Status = ReturnArray(UserArray, Array, Length);

    if (Array)
        FreeItem(Array);

    return SetIrpIoStatus(Irp, Status, sizeof(WDMAUD_DEVICE_INFO));
}

NTSTATUS
NTAPI
WdmAudGetControlDetails(
    IN  PDEVICE_OBJECT DeviceObject,
    IN  PIRP Irp,
    IN  PWDMAUD_DEVICE_INFO DeviceInfo,
    IN  PWDMAUD_CLIENT ClientInfo)
{
    return WdmAudControlDetails(Irp, DeviceInfo, FALSE);
}

NTSTATUS
NTAPI
WdmAudGetLineInfo(
    IN  PDEVICE_OBJECT DeviceObject,
    IN  PIRP Irp,
    IN  PWDMAUD_DEVICE_INFO DeviceInfo,
    IN  PWDMAUD_CLIENT ClientInfo)
{
    MIXER_STATUS Status;

    /* clear hmixer type flag */
    DeviceInfo->Flags &= ~MIXER_OBJECTF_HMIXER;

    /* query mixer library */
    Status = MMixerGetLineInfo(&MixerContext, DeviceInfo->hDevice, DeviceInfo->DeviceIndex, DeviceInfo->Flags, &DeviceInfo->u.MixLine);

    if (Status == MM_STATUS_SUCCESS)
        return SetIrpIoStatus(Irp, STATUS_SUCCESS, sizeof(WDMAUD_DEVICE_INFO));
    else
        return SetIrpIoStatus(Irp, STATUS_UNSUCCESSFUL, sizeof(WDMAUD_DEVICE_INFO));
}

NTSTATUS
NTAPI
WdmAudGetLineControls(
    IN  PDEVICE_OBJECT DeviceObject,
    IN  PIRP Irp,
    IN  PWDMAUD_DEVICE_INFO DeviceInfo,
    IN  PWDMAUD_CLIENT ClientInfo)
{
    LPMIXERLINECONTROLSW Controls = &DeviceInfo->u.MixControls;
    PVOID UserArray = Controls->pamxctrl;
    MIXER_STATUS MixerStatus;
    NTSTATUS Status;
    ULONG Length;
    PVOID Array;

    /* clear hmixer type flag */
    DeviceInfo->Flags &= ~MIXER_OBJECTF_HMIXER;

    /* a search by type or identifier returns one control */
    Status = CaptureArray(UserArray,
                          DeviceInfo->Flags == MIXER_GETLINECONTROLSF_ALL ? Controls->cControls : 1,
                          sizeof(MIXERCONTROLW),
                          TRUE,
                          &Array,
                          &Length);
    if (!NT_SUCCESS(Status))
        return SetIrpIoStatus(Irp, Status, 0);

    /* query mixer library */
    Controls->pamxctrl = Array;
    MixerStatus = MMixerGetLineControls(&MixerContext, DeviceInfo->hDevice, DeviceInfo->DeviceIndex, DeviceInfo->Flags, Controls);
    Controls->pamxctrl = UserArray;

    if (MixerStatus != MM_STATUS_SUCCESS)
        Status = STATUS_UNSUCCESSFUL;
    else if (Array)
        Status = ReturnArray(UserArray, Array, Length);

    if (Array)
        FreeItem(Array);

    return SetIrpIoStatus(Irp, Status, sizeof(WDMAUD_DEVICE_INFO));
}

NTSTATUS
NTAPI
WdmAudSetControlDetails(
    IN  PDEVICE_OBJECT DeviceObject,
    IN  PIRP Irp,
    IN  PWDMAUD_DEVICE_INFO DeviceInfo,
    IN  PWDMAUD_CLIENT ClientInfo)
{
    return WdmAudControlDetails(Irp, DeviceInfo, TRUE);
}

NTSTATUS
NTAPI
WdmAudGetMixerEvent(
    IN  PDEVICE_OBJECT DeviceObject,
    IN  PIRP Irp,
    IN  PWDMAUD_DEVICE_INFO DeviceInfo,
    IN  PWDMAUD_CLIENT ClientInfo)
{
    PLIST_ENTRY Entry;
    PEVENT_ENTRY EventEntry;
    KIRQL OldIrql;

    KeAcquireSpinLock(ClientInfo->Lock, &OldIrql);

    /* enumerate event list and check if there is a new event */
    Entry = ClientInfo->MixerEventList.Flink;

    while(Entry != &ClientInfo->MixerEventList)
    {
        /* grab event entry */
        EventEntry = (PEVENT_ENTRY)CONTAINING_RECORD(Entry, EVENT_ENTRY, Entry);

        if (EventEntry->hMixer == DeviceInfo->hDevice)
        {
            /* found an entry */
            DeviceInfo->u.MixerEvent.hMixer = EventEntry->hMixer;
            DeviceInfo->u.MixerEvent.NotificationType = EventEntry->NotificationType;
            DeviceInfo->u.MixerEvent.Value = EventEntry->Value;

            /* remove entry from list */
            RemoveEntryList(&EventEntry->Entry);
            KeReleaseSpinLock(ClientInfo->Lock, OldIrql);

            /* free event entry */
            FreeItem(EventEntry);

            /* done */
            return SetIrpIoStatus(Irp, STATUS_SUCCESS, sizeof(WDMAUD_DEVICE_INFO));
        }

        /* move to next */
        Entry = Entry->Flink;
    }

    KeReleaseSpinLock(ClientInfo->Lock, OldIrql);

    /* no event entry available */
    return SetIrpIoStatus(Irp, STATUS_UNSUCCESSFUL, sizeof(WDMAUD_DEVICE_INFO));
}

ULONG
WdmAudGetMixerDeviceCount()
{
    return MMixerGetCount(&MixerContext);
}

ULONG
WdmAudGetWaveInDeviceCount()
{
    return MMixerGetWaveInCount(&MixerContext);
}

ULONG
WdmAudGetWaveOutDeviceCount()
{
    return MMixerGetWaveOutCount(&MixerContext);
}

ULONG
WdmAudGetMidiInDeviceCount()
{
    return MMixerGetMidiInCount(&MixerContext);
}

ULONG
WdmAudGetMidiOutDeviceCount()
{
    return MMixerGetWaveOutCount(&MixerContext);
}

NTSTATUS
WdmAudGetPnpNameByIndexAndType(
    IN ULONG DeviceIndex,
    IN SOUND_DEVICE_TYPE DeviceType,
    OUT LPWSTR *DevicePath)
{
    if (DeviceType == WAVE_IN_DEVICE_TYPE || DeviceType == WAVE_OUT_DEVICE_TYPE)
    {
        if (MMixerGetWaveDevicePath(&MixerContext, DeviceType == WAVE_IN_DEVICE_TYPE, DeviceIndex, DevicePath) == MM_STATUS_SUCCESS)
            return STATUS_SUCCESS;
        else
            return STATUS_UNSUCCESSFUL;
    }
    else if (DeviceType == MIDI_IN_DEVICE_TYPE || DeviceType == MIDI_OUT_DEVICE_TYPE)
    {
        if (MMixerGetMidiDevicePath(&MixerContext, DeviceType == MIDI_IN_DEVICE_TYPE, DeviceIndex, DevicePath) == MM_STATUS_SUCCESS)
            return STATUS_SUCCESS;
        else
            return STATUS_UNSUCCESSFUL;
    }
    else if (DeviceType == MIXER_DEVICE_TYPE)
    {
        UNIMPLEMENTED;
    }

    return STATUS_UNSUCCESSFUL;
}

NTSTATUS
WdmAudWaveCapabilities(
    IN PDEVICE_OBJECT DeviceObject,
    IN PWDMAUD_DEVICE_INFO DeviceInfo,
    IN PWDMAUD_CLIENT ClientInfo,
    IN PWDMAUD_DEVICE_EXTENSION DeviceExtension)
{
    MIXER_STATUS Status = MM_STATUS_UNSUCCESSFUL;

    if (DeviceInfo->DeviceType == WAVE_IN_DEVICE_TYPE)
    {
        /* get capabilities */
        Status = MMixerWaveInCapabilities(&MixerContext, DeviceInfo->DeviceIndex, &DeviceInfo->u.WaveInCaps);
    }
    else if (DeviceInfo->DeviceType == WAVE_OUT_DEVICE_TYPE)
    {
        /* get capabilities */
        Status = MMixerWaveOutCapabilities(&MixerContext, DeviceInfo->DeviceIndex, &DeviceInfo->u.WaveOutCaps);
    }

    if (Status == MM_STATUS_SUCCESS)
        return STATUS_SUCCESS;
    else
        return Status;
}

NTSTATUS
WdmAudGetPreferredWaveFormat(
    IN PIRP Irp,
    IN PWDMAUD_DEVICE_INFO DeviceInfo)
{
    PIO_STACK_LOCATION IoStack;
    MIXER_STATUS Status;

    IoStack = IoGetCurrentIrpStackLocation(Irp);
    if (IoStack->Parameters.DeviceIoControl.OutputBufferLength <
        sizeof(WDMAUD_DEVICE_INFO))
    {
        return SetIrpIoStatus(Irp, STATUS_BUFFER_TOO_SMALL, 0);
    }

    if (DeviceInfo->DeviceType != WAVE_IN_DEVICE_TYPE &&
        DeviceInfo->DeviceType != WAVE_OUT_DEVICE_TYPE)
    {
        return SetIrpIoStatus(Irp, STATUS_INVALID_PARAMETER, 0);
    }

    Status = MMixerGetWaveFormat(&MixerContext,
                                 DeviceInfo->DeviceIndex,
                                 DeviceInfo->DeviceType == WAVE_IN_DEVICE_TYPE,
                                 &DeviceInfo->u.WaveFormatExtensible);
    if (Status != MM_STATUS_SUCCESS)
        return SetIrpIoStatus(Irp, STATUS_NOT_SUPPORTED, 0);

    return SetIrpIoStatus(Irp, STATUS_SUCCESS, sizeof(WDMAUD_DEVICE_INFO));
}

NTSTATUS
WdmAudQueryWaveFormat(
    IN PIRP Irp,
    IN PWDMAUD_DEVICE_INFO DeviceInfo)
{
    MIXER_STATUS Status;

    if (DeviceInfo->DeviceType != WAVE_IN_DEVICE_TYPE &&
        DeviceInfo->DeviceType != WAVE_OUT_DEVICE_TYPE)
    {
        return SetIrpIoStatus(Irp, STATUS_INVALID_PARAMETER, 0);
    }

    Status = MMixerQueryWaveFormatSupport(&MixerContext,
                                          DeviceInfo->DeviceIndex,
                                          DeviceInfo->DeviceType == WAVE_IN_DEVICE_TYPE,
                                          &DeviceInfo->u.WaveFormatEx,
                                          sizeof(DeviceInfo->u.WaveFormatExtensible));
    if (Status != MM_STATUS_SUCCESS)
        return SetIrpIoStatus(Irp, STATUS_NOT_SUPPORTED, 0);

    return SetIrpIoStatus(Irp, STATUS_SUCCESS, sizeof(WDMAUD_DEVICE_INFO));
}

NTSTATUS
WdmAudGetWaveMixerId(
    IN PIRP Irp,
    IN PWDMAUD_DEVICE_INFO DeviceInfo)
{
    MIXER_STATUS Status;

    if (DeviceInfo->DeviceType != WAVE_IN_DEVICE_TYPE &&
        DeviceInfo->DeviceType != WAVE_OUT_DEVICE_TYPE)
    {
        return SetIrpIoStatus(Irp, STATUS_INVALID_PARAMETER, 0);
    }

    Status = MMixerGetWaveMixerId(&MixerContext,
                                  DeviceInfo->DeviceIndex,
                                  DeviceInfo->DeviceType == WAVE_IN_DEVICE_TYPE,
                                  &DeviceInfo->u.MixerId);
    if (Status != MM_STATUS_SUCCESS)
        return SetIrpIoStatus(Irp, STATUS_NOT_SUPPORTED, 0);

    return SetIrpIoStatus(Irp, STATUS_SUCCESS, sizeof(WDMAUD_DEVICE_INFO));
}

NTSTATUS
WdmAudGetEndpointState(
    IN PIRP Irp,
    IN PWDMAUD_DEVICE_INFO DeviceInfo)
{
    PIO_STACK_LOCATION IoStack;
    MIXER_STATUS Status;
    ULONG PresenceDetection;
    ULONG IsConnected;

    IoStack = IoGetCurrentIrpStackLocation(Irp);
    if (IoStack->Parameters.DeviceIoControl.OutputBufferLength <
        sizeof(WDMAUD_DEVICE_INFO))
    {
        return SetIrpIoStatus(Irp, STATUS_BUFFER_TOO_SMALL, 0);
    }

    if (DeviceInfo->DeviceType != WAVE_IN_DEVICE_TYPE &&
        DeviceInfo->DeviceType != WAVE_OUT_DEVICE_TYPE)
    {
        return SetIrpIoStatus(Irp, STATUS_INVALID_PARAMETER, 0);
    }

    Status = MMixerGetWaveConnectionState(
        &MixerContext,
        DeviceInfo->DeviceIndex,
        DeviceInfo->DeviceType == WAVE_IN_DEVICE_TYPE,
        &PresenceDetection,
        &IsConnected);
    if (Status == MM_STATUS_INVALID_PARAMETER)
        return SetIrpIoStatus(Irp, STATUS_INVALID_PARAMETER, 0);
    if (Status != MM_STATUS_SUCCESS)
        return SetIrpIoStatus(Irp, STATUS_UNSUCCESSFUL, 0);

    DeviceInfo->u.EndpointState =
        PresenceDetection && !IsConnected
            ? WDMAUD_ENDPOINT_STATE_UNPLUGGED
            : WDMAUD_ENDPOINT_STATE_ACTIVE;
    return SetIrpIoStatus(Irp, STATUS_SUCCESS, sizeof(WDMAUD_DEVICE_INFO));
}

NTSTATUS
WdmAudGetWaveConnector(
    IN PIRP Irp,
    IN PWDMAUD_DEVICE_INFO DeviceInfo)
{
    PIO_STACK_LOCATION IoStack;
    MIXER_STATUS Status;
    LPWSTR DevicePath;
    ULONG PinId, Size, Length;
    NTSTATUS Result = STATUS_SUCCESS;

    PAGED_CODE();
    ASSERT(Irp);
    ASSERT(DeviceInfo);

    IoStack = IoGetCurrentIrpStackLocation(Irp);
    if (IoStack->Parameters.DeviceIoControl.OutputBufferLength <
        sizeof(WDMAUD_DEVICE_INFO))
    {
        return SetIrpIoStatus(Irp, STATUS_BUFFER_TOO_SMALL, 0);
    }

    if (DeviceInfo->DeviceType != WAVE_IN_DEVICE_TYPE &&
        DeviceInfo->DeviceType != WAVE_OUT_DEVICE_TYPE)
    {
        return SetIrpIoStatus(Irp, STATUS_INVALID_PARAMETER, 0);
    }

    DevicePath = NULL;
    PinId = MAXULONG;
    Status = MMixerGetWaveConnector(&MixerContext,
                                    DeviceInfo->DeviceIndex,
                                    DeviceInfo->DeviceType == WAVE_IN_DEVICE_TYPE,
                                    &DevicePath,
                                    &PinId);
    if (Status == MM_STATUS_INVALID_PARAMETER)
        return SetIrpIoStatus(Irp, STATUS_INVALID_PARAMETER, 0);
    if (Status == MM_STATUS_NO_MEMORY)
        return SetIrpIoStatus(Irp, STATUS_INSUFFICIENT_RESOURCES, 0);
    if (Status != MM_STATUS_SUCCESS)
        return SetIrpIoStatus(Irp, STATUS_NOT_FOUND, 0);

    ASSERT(DevicePath);
    ASSERT(PinId != MAXULONG);

    Size = DeviceInfo->u.Connector.DeviceInterfaceStringSize;
    Length = (ULONG)(wcslen(DevicePath) + 1) * sizeof(WCHAR);
    DeviceInfo->u.Connector.DeviceInterfaceStringSize = Length;
    DeviceInfo->u.Connector.PinId = PinId;

    if (Size && Size < Length)
    {
        Result = STATUS_BUFFER_OVERFLOW;
    }
    else if (Size)
    {
        _SEH2_TRY
        {
            ProbeForWrite(DeviceInfo->u.Connector.DeviceInterfaceString, Length, sizeof(WCHAR));
            RtlCopyMemory(DeviceInfo->u.Connector.DeviceInterfaceString, DevicePath, Length);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }

    FreeItem(DevicePath);
    return SetIrpIoStatus(Irp,
                          Result,
                          NT_SUCCESS(Result) || Result == STATUS_BUFFER_OVERFLOW
                              ? sizeof(WDMAUD_DEVICE_INFO)
                              : 0);
}

NTSTATUS
WdmAudMidiCapabilities(
    IN PDEVICE_OBJECT DeviceObject,
    IN PWDMAUD_DEVICE_INFO DeviceInfo,
    IN PWDMAUD_CLIENT ClientInfo,
    IN PWDMAUD_DEVICE_EXTENSION DeviceExtension)
{
    MIXER_STATUS Status = MM_STATUS_UNSUCCESSFUL;

    if (DeviceInfo->DeviceType == MIDI_IN_DEVICE_TYPE)
    {
        /* get capabilities */
        Status = MMixerMidiInCapabilities(&MixerContext, DeviceInfo->DeviceIndex, &DeviceInfo->u.MidiInCaps);
    }
    else if (DeviceInfo->DeviceType == WAVE_OUT_DEVICE_TYPE)
    {
        /* get capabilities */
        Status = MMixerMidiOutCapabilities(&MixerContext, DeviceInfo->DeviceIndex, &DeviceInfo->u.MidiOutCaps);
    }

    if (Status == MM_STATUS_SUCCESS)
        return STATUS_SUCCESS;
    else
        return STATUS_UNSUCCESSFUL;
}

NTSTATUS
NTAPI
WdmAudGetPosition(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PWDMAUD_DEVICE_INFO DeviceInfo,
    _In_ PWDMAUD_CLIENT ClientInfo)
{
    KSAUDIO_POSITION AudioPosition;
    KSPROPERTY Property;
    PFILE_OBJECT FileObject;
    ULONG BytesReturned;
    NTSTATUS Status;

    FileObject = ReferencePin(DeviceObject, ClientInfo, DeviceInfo->hDevice, NULL);
    if (!FileObject)
        return SetIrpIoStatus(Irp, STATUS_UNSUCCESSFUL, sizeof(WDMAUD_DEVICE_INFO));

    /* Get position */
    Property.Set = KSPROPSETID_Audio;
    Property.Id = KSPROPERTY_AUDIO_POSITION;
    Property.Flags = KSPROPERTY_TYPE_GET;

    Status = KsSynchronousIoControlDevice(FileObject, KernelMode, IOCTL_KS_PROPERTY, &Property, sizeof(Property), &AudioPosition, sizeof(AudioPosition), &BytesReturned);
    ObDereferenceObject(FileObject);

    if (NT_SUCCESS(Status))
    {
        DeviceInfo->u.Position = (ULONG)AudioPosition.PlayOffset;
        return SetIrpIoStatus(Irp, STATUS_SUCCESS, sizeof(WDMAUD_DEVICE_INFO));
    }
    else
        return SetIrpIoStatus(Irp, STATUS_UNSUCCESSFUL, sizeof(WDMAUD_DEVICE_INFO));
}


MIXER_STATUS
CreatePinCallback(
    IN PVOID Ctx,
    IN ULONG VirtualDeviceId,
    IN ULONG PinId,
    IN HANDLE hFilter,
    IN PKSPIN_CONNECT PinConnect,
    IN ACCESS_MASK DesiredAccess,
    OUT PHANDLE PinHandle)
{
    ULONG BytesReturned;
    SYSAUDIO_INSTANCE_INFO InstanceInfo;
    NTSTATUS Status;
    PPIN_CREATE_CONTEXT Context = (PPIN_CREATE_CONTEXT)Ctx;

    /* setup property request */
    InstanceInfo.Property.Set = KSPROPSETID_Sysaudio;
    InstanceInfo.Property.Id = KSPROPERTY_SYSAUDIO_INSTANCE_INFO;
    InstanceInfo.Property.Flags = KSPROPERTY_TYPE_SET;
    InstanceInfo.Flags = 0;
    InstanceInfo.DeviceNumber = VirtualDeviceId;

    /* attach to virtual device */
    Status = KsSynchronousIoControlDevice(Context->DeviceExtension->FileObject, KernelMode, IOCTL_KS_PROPERTY, (PVOID)&InstanceInfo, sizeof(SYSAUDIO_INSTANCE_INFO), NULL, 0, &BytesReturned);

    if (!NT_SUCCESS(Status))
        return MM_STATUS_UNSUCCESSFUL;

    /* now create the pin */
    Status = KsCreatePin(Context->DeviceExtension->hSysAudio, PinConnect, DesiredAccess, PinHandle);

    /* check for success */
    if (!NT_SUCCESS(Status))
        return MM_STATUS_UNSUCCESSFUL;

    /* store the handle */
    Status = InsertPinHandle(Context->DeviceExtension, Context->ClientInfo, VirtualDeviceId, PinId, Context->DeviceType, *PinHandle);
    if (!NT_SUCCESS(Status))
    {
        /* failed to insert handle */
        ZwClose(*PinHandle);
        return MM_STATUS_UNSUCCESSFUL;
    }

    return MM_STATUS_SUCCESS;
}

typedef struct
{
    KEVENT Event;
    PPIN_CREATE_CONTEXT Context;
    ULONG DeviceIndex;
    ULONG WaveIn;
    LPWAVEFORMATEX WaveFormat;
    PHANDLE PinHandle;
    MIXER_STATUS Status;
} OPEN_WAVE_WORK, *POPEN_WAVE_WORK;

static
VOID
NTAPI
OpenWaveWorker(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Parameter)
{
    POPEN_WAVE_WORK Work = Parameter;

    UNREFERENCED_PARAMETER(DeviceObject);

    Work->Status = MMixerOpenWave(&MixerContext,
                                  Work->DeviceIndex,
                                  Work->WaveIn,
                                  Work->WaveFormat,
                                  CreatePinCallback,
                                  Work->Context,
                                  Work->PinHandle);
    KeSetEvent(&Work->Event, IO_NO_INCREMENT, FALSE);
}

NTSTATUS
WdmAudControlOpenWave(
    IN  PDEVICE_OBJECT DeviceObject,
    IN  PIRP Irp,
    IN  PWDMAUD_DEVICE_INFO DeviceInfo,
    IN  PWDMAUD_CLIENT ClientInfo)
{
    MIXER_STATUS Status;
    PIN_CREATE_CONTEXT Context;
    LPWAVEFORMATEX WaveFormat;
    OPEN_WAVE_WORK Work;
    PIO_WORKITEM WorkItem;

    WaveFormat = &DeviceInfo->u.WaveFormatEx;
    if ((WaveFormat->wFormatTag == WAVE_FORMAT_PCM && WaveFormat->cbSize != 0) ||
        (WaveFormat->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
         WaveFormat->cbSize !=
             sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) ||
        (WaveFormat->wFormatTag != WAVE_FORMAT_PCM &&
         WaveFormat->wFormatTag != WAVE_FORMAT_EXTENSIBLE))
    {
        return SetIrpIoStatus(Irp, STATUS_INVALID_PARAMETER, 0);
    }

    Context.ClientInfo = ClientInfo;
    Context.DeviceExtension = (PWDMAUD_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
    Context.DeviceType = DeviceInfo->DeviceType;

    WorkItem = IoAllocateWorkItem(DeviceObject);
    if (!WorkItem)
        return SetIrpIoStatus(Irp, STATUS_INSUFFICIENT_RESOURCES, 0);

    KeInitializeEvent(&Work.Event, NotificationEvent, FALSE);
    Work.Context = &Context;
    Work.DeviceIndex = DeviceInfo->DeviceIndex;
    Work.WaveIn = DeviceInfo->DeviceType == WAVE_IN_DEVICE_TYPE;
    Work.WaveFormat = WaveFormat;
    Work.PinHandle = &DeviceInfo->hDevice;
    Work.Status = MM_STATUS_UNSUCCESSFUL;

    IoQueueWorkItem(WorkItem, OpenWaveWorker, DelayedWorkQueue, &Work);
    KeWaitForSingleObject(&Work.Event, Executive, KernelMode, FALSE, NULL);
    IoFreeWorkItem(WorkItem);
    Status = Work.Status;

    if (Status == MM_STATUS_SUCCESS)
        return SetIrpIoStatus(Irp, STATUS_SUCCESS, sizeof(WDMAUD_DEVICE_INFO));
    else
        return SetIrpIoStatus(Irp, STATUS_NOT_SUPPORTED, sizeof(WDMAUD_DEVICE_INFO));
}

NTSTATUS
WdmAudControlOpenMidi(
    IN  PDEVICE_OBJECT DeviceObject,
    IN  PIRP Irp,
    IN  PWDMAUD_DEVICE_INFO DeviceInfo,
    IN  PWDMAUD_CLIENT ClientInfo)
{
    MIXER_STATUS Status;
    PIN_CREATE_CONTEXT Context;

    Context.ClientInfo = ClientInfo;
    Context.DeviceExtension = (PWDMAUD_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
    Context.DeviceType = DeviceInfo->DeviceType;

    Status = MMixerOpenMidi(&MixerContext, DeviceInfo->DeviceIndex, DeviceInfo->DeviceType == MIDI_IN_DEVICE_TYPE, CreatePinCallback, &Context, &DeviceInfo->hDevice);

    if (Status == MM_STATUS_SUCCESS)
        return SetIrpIoStatus(Irp, STATUS_SUCCESS, sizeof(WDMAUD_DEVICE_INFO));
    else
        return SetIrpIoStatus(Irp, STATUS_NOT_SUPPORTED, sizeof(WDMAUD_DEVICE_INFO));
}
