/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The raw input thread: the keyboard, mouse and HID devices, their input and the device services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include <initguid.h>
#include <ntddkbd.h>
#include <ntddmou.h>
#include <hidclass.h>
#include <hidpddi.h>
#include <wdmguid.h>
#include <rimext.h>
#include <devpkey.h>
#include "rawdev.h"

#define NDEBUG
#include <debug.h>

#define W32K_RAW_READ_RECORDS 16
#define W32K_RAW_HID_REPORTS 8
/* The wait also takes the change event and the screen pointer timer */
#define W32K_RAW_MAX_READERS (MAXIMUM_WAIT_OBJECTS - 2)
#define W32K_RAW_DOS_PREFIX L"\\??\\"
#define W32K_RAW_WIN32_PREFIX L"\\\\?\\"

typedef struct _W32K_RAW_READER
{
    LIST_ENTRY Link;
    PW32K_RAW_DEVICE Device;
    UNICODE_STRING SymbolicLink;
    HANDLE File;
    HANDLE EventHandle;
    PKEVENT Event;
    IO_STATUS_BLOCK Iosb;
    BOOLEAN Pending;
    /* The reports of a HID collection are read into a RAWHID that WM_INPUT carries as it is */
    PRAWHID Hid;
    ULONG HidBytes;
    union
    {
        KEYBOARD_INPUT_DATA Keyboard[W32K_RAW_READ_RECORDS];
        MOUSE_INPUT_DATA Mouse[W32K_RAW_READ_RECORDS];
    } Buffer;
} W32K_RAW_READER, *PW32K_RAW_READER;

typedef struct _W32K_RAW_CHANGE
{
    LIST_ENTRY Link;
    BOOLEAN Arrival;
    DWORD Type;
    UNICODE_STRING SymbolicLink;
} W32K_RAW_CHANGE, *PW32K_RAW_CHANGE;

typedef struct _W32K_RAW_SIGNALS *PW32K_RAW_SIGNALS;

typedef struct _W32K_RAW_CLASS
{
    PW32K_RAW_SIGNALS Signals;
    DWORD Type;
} W32K_RAW_CLASS, *PW32K_RAW_CLASS;

typedef struct _W32K_RAW_SIGNALS
{
    KEVENT Changed;
    FAST_MUTEX Lock;
    LIST_ENTRY Changes;
    W32K_RAW_CLASS Keyboard;
    W32K_RAW_CLASS Mouse;
    W32K_RAW_CLASS Hid;
    /* The lock key lights to show, written under the user lock and published by IndicatorsChanged */
    LONG Indicators;
    LONG IndicatorsChanged;
    /* Set once by WakeRITForShutdown: the devices close and no new one opens */
    LONG Shutdown;
} W32K_RAW_SIGNALS;

/* Pause sends E1 1D 45, and Num Lock 45 alone */
#define W32K_SCAN_PAUSE_LEAD 0x1D
#define W32K_SCAN_NUMLOCK 0x45

typedef struct _W32K_RAW_DEVICE_SESSION
{
    PDRIVER_OBJECT W32kRawDriverObject;
    /* The devices that have a handle, guarded by the user lock */
    LIST_ENTRY W32kRawDevices;
    ULONG W32kRawDeviceCount;
    PW32K_RAW_SIGNALS W32kRawSignals;
    LONG W32kRawThreadStarted;
    PW32K_THREAD W32kRawThread;
} W32K_RAW_DEVICE_SESSION;

W32K_DEFINE_SESSION_PART(W32kRawDeviceSession, W32K_RAW_DEVICE_SESSION, NULL);

#define W32kRawDeviceSessionOf() W32K_FULL_SESSION(W32kRawDeviceSession, W32K_RAW_DEVICE_SESSION)
#define W32kRawDriverObject (W32kRawDeviceSessionOf()->W32kRawDriverObject)
#define W32kRawDevices (W32kRawDeviceSessionOf()->W32kRawDevices)
#define W32kRawDeviceCount (W32kRawDeviceSessionOf()->W32kRawDeviceCount)
#define W32kRawSignals (W32kRawDeviceSessionOf()->W32kRawSignals)
#define W32kRawThreadStarted (W32kRawDeviceSessionOf()->W32kRawThreadStarted)
#define W32kRawThread (W32kRawDeviceSessionOf()->W32kRawThread)

static
VOID
NTAPI
W32kRawDeviceCleanup(
    _Inout_ PW32K_USER_OBJECT Object)
{
    PW32K_RAW_DEVICE Device = (PW32K_RAW_DEVICE)Object;

    ASSERT(Device->Injection == NULL);

    if (Device->Name.Buffer != NULL)
        ExFreePoolWithTag(Device->Name.Buffer, W32K_TAG_RAW_DEVICE);
    Device->Name.Buffer = NULL;
    if (Device->Preparsed != NULL)
        ExFreePoolWithTag(Device->Preparsed, W32K_TAG_RAW_DEVICE);
    Device->Preparsed = NULL;
    if (Device->Parent.Buffer != NULL)
        ExFreePoolWithTag(Device->Parent.Buffer, W32K_TAG_RAW_DEVICE);
    Device->Parent.Buffer = NULL;
    if (Device->ExtendedProperty != NULL)
        ExFreePoolWithTag(Device->ExtendedProperty, W32K_TAG_RAW_DEVICE);
    Device->ExtendedProperty = NULL;
    if (Device->File != NULL)
        ObDereferenceObject(Device->File);
    Device->File = NULL;
}

VOID
W32kInitializeRawDevices(
    _In_ PDRIVER_OBJECT DriverObject)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(DriverObject != NULL);
    ASSERT(W32kRawDriverObject == NULL);

    W32kRawDriverObject = DriverObject;
    InitializeListHead(&W32kRawDevices);
    W32kRegisterUserCleanup(W32kUserRawDevice, W32kRawDeviceCleanup);
}

static
VOID
W32kRawDeviceUsage(
    _In_ const W32K_RAW_DEVICE *Device,
    _Out_ PUSHORT Page,
    _Out_ PUSHORT Usage)
{
    switch (Device->Info.dwType)
    {
        case RIM_TYPEKEYBOARD:
            *Page = W32K_RAW_USAGE_PAGE_GENERIC;
            *Usage = W32K_RAW_USAGE_KEYBOARD;
            break;
        case RIM_TYPEMOUSE:
            *Page = W32K_RAW_USAGE_PAGE_GENERIC;
            *Usage = W32K_RAW_USAGE_MOUSE;
            break;
        default:
            ASSERT(Device->Info.dwType == RIM_TYPEHID);
            *Page = Device->Info.hid.usUsagePage;
            *Usage = Device->Info.hid.usUsage;
            break;
    }
}

static
BOOLEAN
W32kRegistrationCovers(
    _In_ const RAWINPUTDEVICE *Registration,
    _In_ USHORT Page,
    _In_ USHORT Usage)
{
    if (Registration->usUsagePage != Page)
        return FALSE;
    switch (Registration->dwFlags & RIDEV_EXMODEMASK)
    {
        case RIDEV_PAGEONLY:
            return TRUE;
        case RIDEV_EXCLUDE:
            return FALSE;
        default:
            return Registration->usUsage == Usage;
    }
}

VOID
W32kPostRawDeviceArrivals(
    _In_ PW32K_WINDOW Target,
    _In_ const RAWINPUTDEVICE *Registration)
{
    PW32K_QUEUE Queue = (Target->Thread != NULL) ? W32kThreadQueue(Target->Thread) : NULL;
    PW32K_RAW_DEVICE Device;
    PLIST_ENTRY Link;
    USHORT Usage;
    USHORT Page;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Registration->dwFlags & RIDEV_DEVNOTIFY);

    if (Queue == NULL)
        return;
    for (Link = W32kRawDevices.Flink; Link != &W32kRawDevices; Link = Link->Flink)
    {
        Device = CONTAINING_RECORD(Link, W32K_RAW_DEVICE, Link);
        W32kRawDeviceUsage(Device, &Page, &Usage);
        if (W32kRegistrationCovers(Registration, Page, Usage))
            W32kPostMessage(Queue, W32kWindowHandle(Target), WM_INPUT_DEVICE_CHANGE, GIDC_ARRIVAL,
                            (LPARAM)Device->Header.Handle);
    }
}

static
NTSTATUS
NTAPI
W32kRawInterfaceChange(
    _In_ PVOID NotificationStructure,
    _Inout_opt_ PVOID Context)
{
    PDEVICE_INTERFACE_CHANGE_NOTIFICATION Notification = NotificationStructure;
    PUNICODE_STRING Name = Notification->SymbolicLinkName;
    PW32K_RAW_CLASS Class = Context;
    PW32K_RAW_SIGNALS Signals;
    PW32K_RAW_CHANGE Change;
    BOOLEAN Arrival;

    PAGED_CODE();
    ASSERT(Class != NULL);
    Signals = Class->Signals;
    ASSERT(Signals != NULL);
    ASSERT(Class == &Signals->Keyboard || Class == &Signals->Mouse || Class == &Signals->Hid);
    ASSERT(Name != NULL);
    ASSERT(!(Name->Length & 1));
    ASSERT(Name->Length <= Name->MaximumLength);

    if (IsEqualGUID(&Notification->Event, &GUID_DEVICE_INTERFACE_ARRIVAL))
        Arrival = TRUE;
    else if (IsEqualGUID(&Notification->Event, &GUID_DEVICE_INTERFACE_REMOVAL))
        Arrival = FALSE;
    else
        return STATUS_SUCCESS;

    Change = ExAllocatePoolZero(PagedPool, sizeof(*Change) + Name->Length + sizeof(WCHAR), W32K_TAG_RAW_DEVICE);
    if (Change == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Change->Arrival = Arrival;
    Change->Type = Class->Type;
    Change->SymbolicLink.Buffer = (PWSTR)(Change + 1);
    Change->SymbolicLink.Length = Name->Length;
    Change->SymbolicLink.MaximumLength = Name->Length + sizeof(WCHAR);
    RtlCopyMemory(Change->SymbolicLink.Buffer, Name->Buffer, Name->Length);

    ExAcquireFastMutex(&Signals->Lock);
    InsertTailList(&Signals->Changes, &Change->Link);
    ExReleaseFastMutex(&Signals->Lock);
    KeSetEvent(&Signals->Changed, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kRawWait(
    _In_ PW32K_RAW_READER Reader,
    _In_ NTSTATUS Status)
{
    PAGED_CODE();

    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(Reader->Event, Executive, KernelMode, FALSE, NULL);
        Status = Reader->Iosb.Status;
    }
    return Status;
}

/* A HID collection: its attributes, its preparsed data and the length of its input reports */
static
NTSTATUS
W32kRawQueryHid(
    _Inout_ PW32K_RAW_READER Reader,
    _Out_ PRID_DEVICE_INFO Info,
    _Out_ PHIDP_PREPARSED_DATA *Preparsed,
    _Out_ PULONG PreparsedSize,
    _Out_ PULONG ReportLength)
{
    HID_COLLECTION_INFORMATION Collection;
    PHIDP_PREPARSED_DATA Data;
    HIDP_CAPS Caps;
    NTSTATUS Status;

    PAGED_CODE();

    *Preparsed = NULL;
    *PreparsedSize = 0;
    *ReportLength = 0;
    RtlZeroMemory(&Collection, sizeof(Collection));
    Status = ZwDeviceIoControlFile(Reader->File, Reader->EventHandle, NULL, NULL, &Reader->Iosb,
                                   IOCTL_HID_GET_COLLECTION_INFORMATION, NULL, 0, &Collection, sizeof(Collection));
    Status = W32kRawWait(Reader, Status);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Collection.DescriptorSize == 0)
        return STATUS_DEVICE_DATA_ERROR;
    Data = ExAllocatePoolZero(PagedPool, Collection.DescriptorSize, W32K_TAG_RAW_DEVICE);
    if (Data == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = ZwDeviceIoControlFile(Reader->File, Reader->EventHandle, NULL, NULL, &Reader->Iosb,
                                   IOCTL_HID_GET_COLLECTION_DESCRIPTOR, NULL, 0, Data, Collection.DescriptorSize);
    Status = W32kRawWait(Reader, Status);
    if (NT_SUCCESS(Status))
        Status = HidP_GetCaps(Data, &Caps);
    if (NT_SUCCESS(Status) && Caps.InputReportByteLength == 0)
        Status = STATUS_DEVICE_DATA_ERROR;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Data, W32K_TAG_RAW_DEVICE);
        return Status;
    }
    Info->hid.dwVendorId = Collection.VendorID;
    Info->hid.dwProductId = Collection.ProductID;
    Info->hid.dwVersionNumber = Collection.VersionNumber;
    Info->hid.usUsagePage = Caps.UsagePage;
    Info->hid.usUsage = Caps.Usage;
    *Preparsed = Data;
    *PreparsedSize = Collection.DescriptorSize;
    *ReportLength = Caps.InputReportByteLength;
    return STATUS_SUCCESS;
}

/* Windows opens the keyboard and mouse collections for itself: their input comes through the keyboard and mouse class devices */
static
BOOLEAN
W32kRawSystemCollection(
    _In_ const RID_DEVICE_INFO_HID *Hid)
{
    if (Hid->usUsagePage != HID_USAGE_PAGE_GENERIC)
        return FALSE;
    return Hid->usUsage == HID_USAGE_GENERIC_POINTER || Hid->usUsage == HID_USAGE_GENERIC_MOUSE ||
           Hid->usUsage == HID_USAGE_GENERIC_KEYBOARD || Hid->usUsage == HID_USAGE_GENERIC_KEYPAD;
}

static
VOID
W32kRawQueryInfo(
    _Inout_ PW32K_RAW_READER Reader,
    _In_ DWORD Type,
    _Out_ PRID_DEVICE_INFO Info,
    _Out_ PKEYBOARD_ATTRIBUTES Keyboard,
    _Out_ PMOUSE_ATTRIBUTES Mouse)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Type == RIM_TYPEKEYBOARD || Type == RIM_TYPEMOUSE);

    RtlZeroMemory(Info, sizeof(*Info));
    RtlZeroMemory(Keyboard, sizeof(*Keyboard));
    RtlZeroMemory(Mouse, sizeof(*Mouse));
    Info->cbSize = sizeof(*Info);
    Info->dwType = Type;
    if (Type == RIM_TYPEKEYBOARD)
    {
        Status = ZwDeviceIoControlFile(Reader->File, Reader->EventHandle, NULL, NULL, &Reader->Iosb,
                                       IOCTL_KEYBOARD_QUERY_ATTRIBUTES, NULL, 0, Keyboard, sizeof(*Keyboard));
        if (!NT_SUCCESS(W32kRawWait(Reader, Status)))
        {
            RtlZeroMemory(Keyboard, sizeof(*Keyboard));
            return;
        }
        Info->keyboard.dwType = Keyboard->KeyboardIdentifier.Type;
        Info->keyboard.dwSubType = Keyboard->KeyboardIdentifier.Subtype;
        Info->keyboard.dwKeyboardMode = Keyboard->KeyboardMode;
        Info->keyboard.dwNumberOfFunctionKeys = Keyboard->NumberOfFunctionKeys;
        Info->keyboard.dwNumberOfIndicators = Keyboard->NumberOfIndicators;
        Info->keyboard.dwNumberOfKeysTotal = Keyboard->NumberOfKeysTotal;
        return;
    }
    Status = ZwDeviceIoControlFile(Reader->File, Reader->EventHandle, NULL, NULL, &Reader->Iosb,
                                   IOCTL_MOUSE_QUERY_ATTRIBUTES, NULL, 0, Mouse, sizeof(*Mouse));
    if (!NT_SUCCESS(W32kRawWait(Reader, Status)))
    {
        RtlZeroMemory(Mouse, sizeof(*Mouse));
        return;
    }
    Info->mouse.dwId = Mouse->MouseIdentifier;
    Info->mouse.dwNumberOfButtons = Mouse->NumberOfButtons;
    Info->mouse.dwSampleRate = Mouse->SampleRate;
    /* TODO: the horizontal wheel of HID mice */
    Info->mouse.fHasHorizontalWheel = FALSE;
}

/* The device the reader opened and the device instance of its parent */
static
VOID
W32kRawQueryDevice(
    _In_ PW32K_RAW_READER Reader,
    _Out_ PFILE_OBJECT *File,
    _Out_ PUNICODE_STRING Parent)
{
    PDEVICE_OBJECT Pdo;
    DEVPROPTYPE Type;
    ULONG Size = 0;
    NTSTATUS Status;

    PAGED_CODE();

    *File = NULL;
    RtlInitEmptyUnicodeString(Parent, NULL, 0);
    Status = ObReferenceObjectByHandle(Reader->File, 0, *IoFileObjectType, KernelMode, (PVOID *)File, NULL);
    if (!NT_SUCCESS(Status))
    {
        *File = NULL;
        return;
    }
    Pdo = IoGetDeviceAttachmentBaseRef((*File)->DeviceObject);
    if (Pdo == NULL)
        return;
    Status = IoGetDevicePropertyData(Pdo, &DEVPKEY_Device_Parent, LOCALE_NEUTRAL, 0, 0, NULL, &Size, &Type);
    if (Status == STATUS_BUFFER_TOO_SMALL && Type == DEVPROP_TYPE_STRING && Size > sizeof(WCHAR) && Size <= MAXUSHORT)
    {
        Parent->Buffer = ExAllocatePoolZero(PagedPool, Size, W32K_TAG_RAW_DEVICE);
        if (Parent->Buffer != NULL)
        {
            Status = IoGetDevicePropertyData(Pdo, &DEVPKEY_Device_Parent, LOCALE_NEUTRAL, 0, Size, Parent->Buffer,
                                             &Size, &Type);
            if (NT_SUCCESS(Status) && Size >= sizeof(WCHAR))
            {
                Parent->MaximumLength = (USHORT)Size;
                Parent->Length = (USHORT)(Size - sizeof(WCHAR));
            }
            else
            {
                ExFreePoolWithTag(Parent->Buffer, W32K_TAG_RAW_DEVICE);
                RtlInitEmptyUnicodeString(Parent, NULL, 0);
            }
        }
    }
    ObDereferenceObject(Pdo);
}

static
BOOLEAN
W32kRawDeviceName(
    _In_ PCUNICODE_STRING SymbolicLink,
    _Out_ PUNICODE_STRING Name)
{
    static const WCHAR DosPrefix[] = W32K_RAW_DOS_PREFIX;
    static const WCHAR Win32Prefix[] = W32K_RAW_WIN32_PREFIX;
    USHORT Prefix = sizeof(DosPrefix) - sizeof(WCHAR);

    PAGED_CODE();
    C_ASSERT(sizeof(DosPrefix) == sizeof(Win32Prefix));

    Name->Length = SymbolicLink->Length;
    Name->MaximumLength = SymbolicLink->Length + sizeof(WCHAR);
    Name->Buffer = ExAllocatePoolZero(PagedPool, Name->MaximumLength, W32K_TAG_RAW_DEVICE);
    if (Name->Buffer == NULL)
        return FALSE;
    RtlCopyMemory(Name->Buffer, SymbolicLink->Buffer, SymbolicLink->Length);
    if (SymbolicLink->Length >= Prefix && RtlEqualMemory(SymbolicLink->Buffer, DosPrefix, Prefix))
        RtlCopyMemory(Name->Buffer, Win32Prefix, Prefix);
    return TRUE;
}

static
VOID
W32kRawIssueRead(
    _Inout_ PW32K_RAW_READER Reader)
{
    LARGE_INTEGER Offset;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!Reader->Pending);

    Offset.QuadPart = 0;
    if (Reader->Hid != NULL)
        Status = ZwReadFile(Reader->File, Reader->EventHandle, NULL, NULL, &Reader->Iosb, Reader->Hid->bRawData,
                            Reader->HidBytes, &Offset, NULL);
    else
        Status = ZwReadFile(Reader->File, Reader->EventHandle, NULL, NULL, &Reader->Iosb, &Reader->Buffer,
                            sizeof(Reader->Buffer), &Offset, NULL);
    Reader->Pending = !NT_ERROR(Status);
}

static
VOID
W32kRawCloseReader(
    _Inout_ PW32K_RAW_READER Reader)
{
    PW32K_RAW_DEVICE Device = Reader->Device;
    USHORT Usage;
    USHORT Page;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    if (Reader->File != NULL)
        ZwClose(Reader->File);
    if (Reader->Pending)
        KeWaitForSingleObject(Reader->Event, Executive, KernelMode, FALSE, NULL);
    Reader->Pending = FALSE;
    if (Reader->Event != NULL)
        ObDereferenceObject(Reader->Event);
    if (Reader->EventHandle != NULL)
        ZwClose(Reader->EventHandle);
    RemoveEntryList(&Reader->Link);

    if (Device != NULL)
    {
        W32kEnterUserExclusive();
        ASSERT(W32kRawDeviceCount != 0);
        ASSERT(Device->Injector == NULL);
        W32kRawDeviceUsage(Device, &Page, &Usage);
        RemoveEntryList(&Device->Link);
        W32kRawDeviceCount--;
        W32kNotifyRawDevice(Device->Header.Handle, Page, Usage, GIDC_REMOVAL);
        W32kRimDeviceChanged(Device, RIM_DEVICE_DESTROYED);
        W32kDestroyUserObject(Device);
        W32kLeaveUser();
    }
    if (Reader->Hid != NULL)
        ExFreePoolWithTag(Reader->Hid, W32K_TAG_RAW_DEVICE);
    if (Reader->SymbolicLink.Buffer != NULL)
        ExFreePoolWithTag(Reader->SymbolicLink.Buffer, W32K_TAG_RAW_DEVICE);
    ExFreePoolWithTag(Reader, W32K_TAG_RAW_DEVICE);
}

static
PW32K_RAW_READER
W32kRawFindReader(
    _In_ PLIST_ENTRY Readers,
    _In_ PCUNICODE_STRING SymbolicLink)
{
    PW32K_RAW_READER Reader;
    PLIST_ENTRY Link;

    PAGED_CODE();

    for (Link = Readers->Flink; Link != Readers; Link = Link->Flink)
    {
        Reader = CONTAINING_RECORD(Link, W32K_RAW_READER, Link);
        if (RtlEqualUnicodeString(&Reader->SymbolicLink, SymbolicLink, TRUE))
            return Reader;
    }
    return NULL;
}

static
VOID
W32kRawOpenDevice(
    _Inout_ PLIST_ENTRY Readers,
    _In_ ULONG ReaderCount,
    _In_ const W32K_RAW_CHANGE *Change)
{
    OBJECT_ATTRIBUTES Attributes;
    PHIDP_PREPARSED_DATA Preparsed = NULL;
    KEYBOARD_ATTRIBUTES Keyboard;
    MOUSE_ATTRIBUTES Mouse;
    PFILE_OBJECT File;
    PW32K_RAW_READER Reader;
    PW32K_RAW_DEVICE Device;
    RID_DEVICE_INFO Info;
    UNICODE_STRING Parent;
    UNICODE_STRING Name;
    ULONG PreparsedSize = 0;
    ULONG ReportLength = 0;
    HANDLE Handle;
    NTSTATUS Status;
    USHORT Usage;
    USHORT Page;

    PAGED_CODE();
    ASSERT(Change->Arrival);

    if (ReaderCount >= W32K_RAW_MAX_READERS || W32kRawFindReader(Readers, &Change->SymbolicLink) != NULL)
        return;
    Reader = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Reader), W32K_TAG_RAW_DEVICE);
    if (Reader == NULL)
        return;
    InsertTailList(Readers, &Reader->Link);
    Reader->SymbolicLink.Buffer = ExAllocatePoolZero(PagedPool, Change->SymbolicLink.MaximumLength, W32K_TAG_RAW_DEVICE);
    if (Reader->SymbolicLink.Buffer == NULL)
    {
        W32kRawCloseReader(Reader);
        return;
    }
    Reader->SymbolicLink.MaximumLength = Change->SymbolicLink.MaximumLength;
    RtlCopyUnicodeString(&Reader->SymbolicLink, &Change->SymbolicLink);

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateEvent(&Reader->EventHandle, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    if (NT_SUCCESS(Status))
        Status = ObReferenceObjectByHandle(Reader->EventHandle, EVENT_ALL_ACCESS, *ExEventObjectType, KernelMode,
                                           (PVOID *)&Reader->Event, NULL);
    if (!NT_SUCCESS(Status))
    {
        Reader->Event = NULL;
        W32kRawCloseReader(Reader);
        return;
    }
    InitializeObjectAttributes(&Attributes, &Reader->SymbolicLink, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&Reader->File, GENERIC_READ, &Attributes, &Reader->Iosb, NULL, 0,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN, 0, NULL, 0);
    if (!NT_SUCCESS(Status))
    {
        Reader->File = NULL;
        W32kRawCloseReader(Reader);
        return;
    }
    RtlZeroMemory(&Keyboard, sizeof(Keyboard));
    RtlZeroMemory(&Mouse, sizeof(Mouse));
    if (Change->Type == RIM_TYPEHID)
    {
        RtlZeroMemory(&Info, sizeof(Info));
        Info.cbSize = sizeof(Info);
        Info.dwType = RIM_TYPEHID;
        Status = W32kRawQueryHid(Reader, &Info, &Preparsed, &PreparsedSize, &ReportLength);
        if (NT_SUCCESS(Status) && W32kRawSystemCollection(&Info.hid))
        {
            ExFreePoolWithTag(Preparsed, W32K_TAG_RAW_DEVICE);
            Status = STATUS_NOT_SUPPORTED;
        }
        if (NT_SUCCESS(Status) && ReportLength > (MAXULONG - FIELD_OFFSET(RAWHID, bRawData)) / W32K_RAW_HID_REPORTS)
        {
            ExFreePoolWithTag(Preparsed, W32K_TAG_RAW_DEVICE);
            Status = STATUS_INTEGER_OVERFLOW;
        }
        if (NT_SUCCESS(Status))
        {
            Reader->HidBytes = ReportLength * W32K_RAW_HID_REPORTS;
            Reader->Hid = ExAllocatePoolZero(NonPagedPoolNx, FIELD_OFFSET(RAWHID, bRawData) + Reader->HidBytes,
                                             W32K_TAG_RAW_DEVICE);
            if (Reader->Hid == NULL)
            {
                ExFreePoolWithTag(Preparsed, W32K_TAG_RAW_DEVICE);
                Status = STATUS_INSUFFICIENT_RESOURCES;
            }
        }
        if (!NT_SUCCESS(Status))
        {
            W32kRawCloseReader(Reader);
            return;
        }
        Reader->Hid->dwSizeHid = ReportLength;
        /* TODO: the digitizer collections of touch screens and pens become pointer input */
        /* TODO: open a HID collection only while a registration covers it */
    }
    else
    {
        W32kRawQueryInfo(Reader, Change->Type, &Info, &Keyboard, &Mouse);
    }
    if (!W32kRawDeviceName(&Change->SymbolicLink, &Name))
    {
        if (Preparsed != NULL)
            ExFreePoolWithTag(Preparsed, W32K_TAG_RAW_DEVICE);
        W32kRawCloseReader(Reader);
        return;
    }
    W32kRawQueryDevice(Reader, &File, &Parent);

    W32kEnterUserExclusive();
    Device = W32kCreateUserObject(W32kUserRawDevice, sizeof(*Device), NULL, &Handle);
    if (Device != NULL)
    {
        Device->Info = Info;
        Device->Name = Name;
        Device->Preparsed = Preparsed;
        Device->PreparsedSize = PreparsedSize;
        Device->ReportLength = ReportLength;
        Device->File = File;
        Device->Parent = Parent;
        if (Info.dwType == RIM_TYPEKEYBOARD)
            Device->Attributes.Keyboard = Keyboard;
        else if (Info.dwType == RIM_TYPEMOUSE)
            Device->Attributes.Mouse = Mouse;
        InsertTailList(&W32kRawDevices, &Device->Link);
        W32kRawDeviceCount++;
        Reader->Device = Device;
        W32kRawDeviceUsage(Device, &Page, &Usage);
        W32kNotifyRawDevice(Handle, Page, Usage, GIDC_ARRIVAL);
        W32kRimDeviceChanged(Device, RIM_DEVICE_CREATED);
    }
    W32kLeaveUser();
    if (Device == NULL)
    {
        ExFreePoolWithTag(Name.Buffer, W32K_TAG_RAW_DEVICE);
        if (File != NULL)
            ObDereferenceObject(File);
        if (Parent.Buffer != NULL)
            ExFreePoolWithTag(Parent.Buffer, W32K_TAG_RAW_DEVICE);
        if (Preparsed != NULL)
            ExFreePoolWithTag(Preparsed, W32K_TAG_RAW_DEVICE);
        W32kRawCloseReader(Reader);
        return;
    }
    W32kRawIssueRead(Reader);
}

static
VOID
W32kRawKeyboardRecord(
    _In_ PW32K_RAW_DEVICE Device,
    _In_ const KEYBOARD_INPUT_DATA *Data)
{
    KEYBDINPUT Key;

    ASSERT(W32kIsUserLockedExclusive());

    if (Data->MakeCode == KEYBOARD_OVERRUN_MAKE_CODE)
        return;
    if (Data->Flags & KEY_E1)
    {
        Device->PauseLead = Data->MakeCode == W32K_SCAN_PAUSE_LEAD;
        return;
    }
    RtlZeroMemory(&Key, sizeof(Key));
    Key.wScan = Data->MakeCode;
    if (Device->PauseLead && Data->MakeCode == W32K_SCAN_NUMLOCK)
        Key.wVk = VK_PAUSE;
    else
        Key.dwFlags = KEYEVENTF_SCANCODE;
    Device->PauseLead = FALSE;
    if (Data->Flags & KEY_E0)
        Key.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    if (Data->Flags & KEY_BREAK)
        Key.dwFlags |= KEYEVENTF_KEYUP;
    Key.dwExtraInfo = Data->ExtraInformation;
    W32kKeyEvent(&Key, Device->Header.Handle, 0);
}

static
VOID
W32kRawMouseRecord(
    _In_ PW32K_RAW_DEVICE Device,
    _In_ const MOUSE_INPUT_DATA *Data)
{
    USHORT Buttons = Data->ButtonFlags;
    MOUSEINPUT Mouse;
    RAWMOUSE Raw;

    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&Raw, sizeof(Raw));
    Raw.usFlags = Data->Flags;
    Raw.usButtonFlags = Data->ButtonFlags;
    Raw.usButtonData = Data->ButtonData;
    Raw.ulRawButtons = Data->RawButtons;
    Raw.lLastX = Data->LastX;
    Raw.lLastY = Data->LastY;
    Raw.ulExtraInformation = Data->ExtraInformation;

    RtlZeroMemory(&Mouse, sizeof(Mouse));
    Mouse.dx = Data->LastX;
    Mouse.dy = Data->LastY;
    if ((Data->Flags & MOUSE_MOVE_ABSOLUTE) || Data->LastX != 0 || Data->LastY != 0)
        Mouse.dwFlags |= MOUSEEVENTF_MOVE;
    if (Data->Flags & MOUSE_MOVE_ABSOLUTE)
        Mouse.dwFlags |= MOUSEEVENTF_ABSOLUTE;
    if (Data->Flags & MOUSE_VIRTUAL_DESKTOP)
        Mouse.dwFlags |= MOUSEEVENTF_VIRTUALDESK;
    if (Buttons & MOUSE_LEFT_BUTTON_DOWN)
        Mouse.dwFlags |= MOUSEEVENTF_LEFTDOWN;
    if (Buttons & MOUSE_LEFT_BUTTON_UP)
        Mouse.dwFlags |= MOUSEEVENTF_LEFTUP;
    if (Buttons & MOUSE_RIGHT_BUTTON_DOWN)
        Mouse.dwFlags |= MOUSEEVENTF_RIGHTDOWN;
    if (Buttons & MOUSE_RIGHT_BUTTON_UP)
        Mouse.dwFlags |= MOUSEEVENTF_RIGHTUP;
    if (Buttons & MOUSE_MIDDLE_BUTTON_DOWN)
        Mouse.dwFlags |= MOUSEEVENTF_MIDDLEDOWN;
    if (Buttons & MOUSE_MIDDLE_BUTTON_UP)
        Mouse.dwFlags |= MOUSEEVENTF_MIDDLEUP;
    if (Buttons & MOUSE_WHEEL)
    {
        Mouse.dwFlags |= MOUSEEVENTF_WHEEL;
        Mouse.mouseData = (DWORD)(LONG)(SHORT)Data->ButtonData;
    }
    else if (Buttons & MOUSE_HWHEEL)
    {
        Mouse.dwFlags |= MOUSEEVENTF_HWHEEL;
        Mouse.mouseData = (DWORD)(LONG)(SHORT)Data->ButtonData;
    }
    else if (Buttons & (MOUSE_BUTTON_4_DOWN | MOUSE_BUTTON_4_UP | MOUSE_BUTTON_5_DOWN | MOUSE_BUTTON_5_UP))
    {
        /* FIXME: one record that changes both extended buttons posts the legacy messages of the first only */
        Mouse.mouseData = (Buttons & (MOUSE_BUTTON_4_DOWN | MOUSE_BUTTON_4_UP)) ? XBUTTON1 : XBUTTON2;
        if (Buttons & ((Mouse.mouseData == XBUTTON1) ? MOUSE_BUTTON_4_DOWN : MOUSE_BUTTON_5_DOWN))
            Mouse.dwFlags |= MOUSEEVENTF_XDOWN;
        if (Buttons & ((Mouse.mouseData == XBUTTON1) ? MOUSE_BUTTON_4_UP : MOUSE_BUTTON_5_UP))
            Mouse.dwFlags |= MOUSEEVENTF_XUP;
    }
    /* FIXME: a record that turns a wheel and changes an extended button posts the wheel message only */
    Mouse.dwExtraInfo = Data->ExtraInformation;
    W32kMouseEvent(&Mouse, Device->Header.Handle, &Raw);
}

static
PW32K_DESKTOP
W32kRawFollowInputDesktop(
    _Inout_ PW32K_THREAD W32Thread)
{
    PW32K_DESKTOP Input = W32kGetInputDesktop();
    PW32K_DESKTOP Previous = W32Thread->Desktop;

    ASSERT(W32kIsUserLockedExclusive());

    if (Previous == Input)
        return NULL;
    if (Input != NULL)
        ObReferenceObject(Input);
    W32Thread->Desktop = Input;
    W32Thread->DesktopHandle = NULL;
    return Previous;
}

static
VOID
W32kRawReadDone(
    _Inout_ PW32K_RAW_READER Reader,
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_RAW_DEVICE Device = Reader->Device;
    PW32K_DESKTOP Previous;
    ULONG_PTR Bytes;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    ASSERT(Reader->Pending);
    ASSERT(Device != NULL);

    Reader->Pending = FALSE;
    if (!NT_SUCCESS(Reader->Iosb.Status))
    {
        W32kRawCloseReader(Reader);
        return;
    }
    Bytes = Reader->Iosb.Information;
    if (Reader->Hid != NULL)
    {
        ASSERT(Device->Info.dwType == RIM_TYPEHID);
        ASSERT(Bytes <= Reader->HidBytes);
        ASSERT(Reader->Hid->dwSizeHid == Device->ReportLength);
        Count = (ULONG)(Bytes / Device->ReportLength);
        ASSERT(Count <= W32K_RAW_HID_REPORTS);
        Reader->Hid->dwCount = Count;
    }
    else
    {
        ASSERT(Bytes <= sizeof(Reader->Buffer));
        Count = (ULONG)(Bytes / ((Device->Info.dwType == RIM_TYPEKEYBOARD) ? sizeof(KEYBOARD_INPUT_DATA) :
                                                                             sizeof(MOUSE_INPUT_DATA)));
        ASSERT(Count <= W32K_RAW_READ_RECORDS);
    }

    W32kEnterUserExclusive();
    Previous = W32kRawFollowInputDesktop(W32Thread);
    if (Bytes != 0 && W32kRimDeviceInput(Device, (Reader->Hid != NULL) ? (PVOID)Reader->Hid->bRawData : (PVOID)&Reader->Buffer,
                                         (ULONG)Bytes))
        Count = 0;
    if (Reader->Hid != NULL && Count != 0)
    {
        W32kDeliverRawHid(Device->Info.hid.usUsagePage, Device->Info.hid.usUsage, Device->Header.Handle, Reader->Hid,
                          FIELD_OFFSET(RAWHID, bRawData) + Count * Device->ReportLength, W32kGetTickCount());
    }
    for (Index = 0; Reader->Hid == NULL && Index < Count; Index++)
    {
        if (Device->Info.dwType == RIM_TYPEKEYBOARD)
            W32kRawKeyboardRecord(Device, &Reader->Buffer.Keyboard[Index]);
        else
            W32kRawMouseRecord(Device, &Reader->Buffer.Mouse[Index]);
    }
    W32kLeaveUser();
    if (Previous != NULL)
        ObDereferenceObject(Previous);
    W32kRawIssueRead(Reader);
}

/* IOCTL_KEYBOARD_SET_INDICATORS to one keyboard, on an event of its own: the reader may have a read pending */
static
VOID
W32kRawSetIndicators(
    _In_ PW32K_RAW_READER Reader,
    _In_ USHORT Indicators)
{
    KEYBOARD_INDICATOR_PARAMETERS Parameters;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb;
    HANDLE Event;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Reader->File != NULL);

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateEvent(&Event, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    if (!NT_SUCCESS(Status))
        return;
    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.LedFlags = Indicators;
    Status = ZwDeviceIoControlFile(Reader->File, Event, NULL, NULL, &Iosb, IOCTL_KEYBOARD_SET_INDICATORS, &Parameters,
                                   sizeof(Parameters), NULL, 0);
    if (Status == STATUS_PENDING)
        ZwWaitForSingleObject(Event, FALSE, NULL);
    ZwClose(Event);
}

static
VOID
W32kRawSetAllIndicators(
    _In_ PLIST_ENTRY Readers,
    _In_ USHORT Indicators)
{
    PW32K_RAW_READER Reader;
    PLIST_ENTRY Link;

    PAGED_CODE();

    for (Link = Readers->Flink; Link != Readers; Link = Link->Flink)
    {
        Reader = CONTAINING_RECORD(Link, W32K_RAW_READER, Link);
        if (Reader->File != NULL && Reader->Device != NULL && Reader->Device->Info.dwType == RIM_TYPEKEYBOARD)
            W32kRawSetIndicators(Reader, Indicators);
    }
}

/* The lock keys changed: the RIT, which owns the keyboards, sets their lights */
VOID
NTAPI
W32kKeyboardIndicatorsChanged(
    _In_ USHORT Indicators)
{
    PW32K_RAW_SIGNALS Signals = W32kRawSignals;
    LONG Previous;

    ASSERT(W32kIsUserLockedExclusive());

    if (Signals == NULL)
        return;
    InterlockedExchange(&Signals->Indicators, Indicators);
    Previous = InterlockedExchange(&Signals->IndicatorsChanged, TRUE);
    ASSERT(Previous == FALSE || Previous == TRUE);
    KeSetEvent(&Signals->Changed, IO_NO_INCREMENT, FALSE);
}

static
ULONG
W32kRawApplyChanges(
    _Inout_ PLIST_ENTRY Readers,
    _In_ ULONG ReaderCount)
{
    PW32K_RAW_SIGNALS Signals = W32kRawSignals;
    PW32K_RAW_READER Reader;
    PW32K_RAW_CHANGE Change;
    LIST_ENTRY Pending;
    PLIST_ENTRY Link;
    BOOLEAN Arrived = FALSE;

    PAGED_CODE();

    InitializeListHead(&Pending);
    ExAcquireFastMutex(&Signals->Lock);
    KeClearEvent(&Signals->Changed);
    while (!IsListEmpty(&Signals->Changes))
        InsertTailList(&Pending, RemoveHeadList(&Signals->Changes));
    ExReleaseFastMutex(&Signals->Lock);

    while (!IsListEmpty(&Pending))
    {
        Change = CONTAINING_RECORD(RemoveHeadList(&Pending), W32K_RAW_CHANGE, Link);
        Reader = Change->Arrival ? NULL : W32kRawFindReader(Readers, &Change->SymbolicLink);
        if (Change->Arrival)
        {
            if (!ReadAcquire(&Signals->Shutdown))
            {
                W32kRawOpenDevice(Readers, ReaderCount, Change);
                Arrived = Arrived || Change->Type == RIM_TYPEKEYBOARD;
            }
        }
        else if (Reader != NULL)
        {
            W32kRawCloseReader(Reader);
        }
        ExFreePoolWithTag(Change, W32K_TAG_RAW_DEVICE);
        ReaderCount = 0;
        for (Link = Readers->Flink; Link != Readers; Link = Link->Flink)
            ReaderCount++;
    }
    if (ReadAcquire(&Signals->Shutdown))
    {
        while (!IsListEmpty(Readers))
            W32kRawCloseReader(CONTAINING_RECORD(Readers->Flink, W32K_RAW_READER, Link));
        return 0;
    }
    /* The event was cleared before the flag is read: a change published after this read signals it again */
    if (InterlockedExchange(&Signals->IndicatorsChanged, FALSE) || Arrived)
        W32kRawSetAllIndicators(Readers, (USHORT)ReadAcquire(&Signals->Indicators));
    return ReaderCount;
}

/* A device that arrives later is reported on a system thread outside the session: the context carries what it needs */
static
NTSTATUS
W32kRawRegisterClass(
    _In_ const GUID *Interface,
    _Inout_ PW32K_RAW_CLASS Class,
    _In_ DWORD Type,
    _Out_ PVOID *Entry)
{
    PAGED_CODE();
    ASSERT(Class->Signals == NULL);

    Class->Signals = W32kRawSignals;
    Class->Type = Type;
    return IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,
                                          PNPNOTIFY_DEVICE_INTERFACE_INCLUDE_EXISTING_INTERFACES, (PVOID)Interface,
                                          W32kRawDriverObject, W32kRawInterfaceChange, Class, Entry);
}

/* The desktop windows have no thread here; to programs they belong to the raw input thread of the session */
PW32K_THREAD
W32kDesktopWindowThread(VOID)
{
    ASSERT(W32kIsUserLocked());
    return W32kRawThread;
}

VOID
W32kRawInputThreadExit(
    _In_ PW32K_THREAD W32Thread)
{
    ASSERT(W32kIsUserLockedExclusive());
    if (W32kRawThread == W32Thread)
        W32kRawThread = NULL;
}

static
VOID
W32kRawInputThread(
    _In_ PW32K_THREAD W32Thread,
    _In_ PKWAIT_BLOCK WaitBlocks)
{
    PVOID Objects[MAXIMUM_WAIT_OBJECTS];
    PW32K_RAW_READER Waiting[MAXIMUM_WAIT_OBJECTS];
    PW32K_RAW_READER Reader;
    LIST_ENTRY Readers;
    PLIST_ENTRY Link;
    ULONG ReaderCount = 0;
    ULONG Count;
    NTSTATUS Status;

    PAGED_CODE();

    InitializeListHead(&Readers);
    for (;;)
    {
        Objects[0] = &W32kRawSignals->Changed;
        Waiting[0] = NULL;
        Objects[1] = W32kScreenPointerTimer();
        Waiting[1] = NULL;
        Objects[2] = W32kDisplayChangeEvent();
        Waiting[2] = NULL;
        Count = 3;
        for (Link = Readers.Flink; Link != &Readers && Count < MAXIMUM_WAIT_OBJECTS; Link = Link->Flink)
        {
            Reader = CONTAINING_RECORD(Link, W32K_RAW_READER, Link);
            if (!Reader->Pending)
                continue;
            Objects[Count] = Reader->Event;
            Waiting[Count] = Reader;
            Count++;
        }
        Status = KeWaitForMultipleObjects(Count, Objects, WaitAny, UserRequest, KernelMode, FALSE, NULL, WaitBlocks);
        if (Status == STATUS_WAIT_0)
        {
            ReaderCount = W32kRawApplyChanges(&Readers, ReaderCount);
            continue;
        }
        if (Status == STATUS_WAIT_1)
        {
            W32kEnterUserExclusive();
            W32kStepScreenPointer();
            W32kLeaveUser();
            continue;
        }
        if (Status == STATUS_WAIT_2)
        {
            W32kProcessDisplayChanges();
            continue;
        }
        if (Status > STATUS_WAIT_2 && Status < STATUS_WAIT_0 + Count)
        {
            Reader = Waiting[Status - STATUS_WAIT_0];
            ASSERT(Reader != NULL);
            W32kRawReadDone(Reader, W32Thread);
            ReaderCount = 0;
            for (Link = Readers.Flink; Link != &Readers; Link = Link->Flink)
                ReaderCount++;
        }
        /* TODO: leave the loop and close the devices when the session ends */
    }
}

NTSTATUS
NTAPI
NtUserCreateSystemThreads(VOID)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_RAW_SIGNALS Signals;
    PKWAIT_BLOCK WaitBlocks;
    PVOID KeyboardEntry = NULL;
    PVOID MouseEntry = NULL;
    PVOID HidEntry = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    if (W32Process == NULL || W32Thread == NULL || !(W32Process->Flags & W32K_PROCESS_CSRSS))
        return STATUS_ACCESS_DENIED;
    if (InterlockedCompareExchange(&W32kRawThreadStarted, 1, 0) != 0)
        return STATUS_ACCESS_DENIED;

    Signals = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Signals), W32K_TAG_RAW_DEVICE);
    WaitBlocks = ExAllocatePoolZero(NonPagedPoolNx, MAXIMUM_WAIT_OBJECTS * sizeof(KWAIT_BLOCK), W32K_TAG_RAW_DEVICE);
    if (Signals == NULL || WaitBlocks == NULL)
    {
        if (Signals != NULL)
            ExFreePoolWithTag(Signals, W32K_TAG_RAW_DEVICE);
        if (WaitBlocks != NULL)
            ExFreePoolWithTag(WaitBlocks, W32K_TAG_RAW_DEVICE);
        InterlockedExchange(&W32kRawThreadStarted, 0);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    KeInitializeEvent(&Signals->Changed, NotificationEvent, FALSE);
    ExInitializeFastMutex(&Signals->Lock);
    InitializeListHead(&Signals->Changes);
    W32kRawSignals = Signals;

    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    W32kRawThread = W32Thread;
    InterlockedExchange(&Signals->Indicators, W32kGetKeyboardIndicators());
    W32kLeaveUser();
    /* A device gives each report to one reader: a second session that reads it takes keys and clicks from the console */
    if (NT_SUCCESS(Status) && !W32kSessionOwnsConsole())
    {
        W32kRawInputThread(W32Thread, WaitBlocks);
        return STATUS_SUCCESS;
    }
    if (NT_SUCCESS(Status))
        Status = W32kRawRegisterClass(&GUID_DEVINTERFACE_KEYBOARD, &Signals->Keyboard, RIM_TYPEKEYBOARD, &KeyboardEntry);
    if (NT_SUCCESS(Status))
        Status = W32kRawRegisterClass(&GUID_DEVINTERFACE_MOUSE, &Signals->Mouse, RIM_TYPEMOUSE, &MouseEntry);
    if (NT_SUCCESS(Status))
        Status = W32kRawRegisterClass(&GUID_DEVINTERFACE_HID, &Signals->Hid, RIM_TYPEHID, &HidEntry);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32kfull: no raw input devices: 0x%08lx\n", Status);
        if (KeyboardEntry != NULL)
            IoUnregisterPlugPlayNotification(KeyboardEntry);
        if (MouseEntry != NULL)
            IoUnregisterPlugPlayNotification(MouseEntry);
        /* FIXME: the thread stays registered as started, so the raw input thread cannot be started again */
        return Status;
    }

    W32kRawInputThread(W32Thread, WaitBlocks);
    return STATUS_SUCCESS;
}

UINT
NTAPI
NtUserGetRawInputDeviceList(
    _Out_writes_opt_(*Count) PRAWINPUTDEVICELIST List,
    _Inout_ PUINT Count,
    _In_ UINT Size)
{
    PRAWINPUTDEVICELIST Copy = NULL;
    PW32K_RAW_DEVICE Device;
    PLIST_ENTRY Link;
    NTSTATUS Status = STATUS_SUCCESS;
    UINT Capacity = 0;
    UINT Devices = 0;
    UINT Index = 0;

    PAGED_CODE();

    if (Size != sizeof(RAWINPUTDEVICELIST))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return (UINT)-1;
    }
    if (Count == NULL)
    {
        W32kSetLastError(ERROR_NOACCESS);
        return (UINT)-1;
    }
    _SEH2_TRY
    {
        ProbeForRead(Count, sizeof(*Count), sizeof(ULONG));
        Capacity = *Count;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return (UINT)-1;
    }

    W32kEnterUserShared();
    Devices = W32kRawDeviceCount;
    if (List != NULL && Devices != 0 && Capacity >= Devices)
    {
        Copy = ExAllocatePoolZero(PagedPool, Devices * sizeof(RAWINPUTDEVICELIST), W32K_TAG_RAW_DEVICE);
        for (Link = W32kRawDevices.Flink; Copy != NULL && Link != &W32kRawDevices; Link = Link->Flink)
        {
            Device = CONTAINING_RECORD(Link, W32K_RAW_DEVICE, Link);
            ASSERT(Index < Devices);
            Copy[Index].hDevice = Device->Header.Handle;
            Copy[Index].dwType = Device->Info.dwType;
            Index++;
        }
        ASSERT(Copy == NULL || Index == Devices);
    }
    W32kLeaveUser();

    _SEH2_TRY
    {
        if (List == NULL || Capacity < Devices)
        {
            ProbeForWrite(Count, sizeof(*Count), sizeof(ULONG));
            *Count = Devices;
        }
        else if (Copy != NULL)
        {
            ProbeForWrite(List, Devices * sizeof(RAWINPUTDEVICELIST), sizeof(ULONG));
            RtlCopyMemory(List, Copy, Devices * sizeof(RAWINPUTDEVICELIST));
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (Copy != NULL)
        ExFreePoolWithTag(Copy, W32K_TAG_RAW_DEVICE);

    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return (UINT)-1;
    }
    if (List == NULL)
        return 0;
    if (Capacity < Devices)
    {
        W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
        return (UINT)-1;
    }
    if (Devices != 0 && Copy == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return (UINT)-1;
    }
    return Devices;
}

UINT
NTAPI
NtUserGetRawInputDeviceInfo(
    _In_opt_ HANDLE Handle,
    _In_ UINT Command,
    _Inout_updates_bytes_opt_(*Size) PVOID Data,
    _Inout_ PUINT Size)
{
    PW32K_RAW_DEVICE Device;
    RID_DEVICE_INFO Info;
    NTSTATUS Status = STATUS_SUCCESS;
    PVOID Preparsed = NULL;
    PWSTR Name = NULL;
    UINT PreparsedSize = 0;
    UINT Capacity = 0;
    UINT Needed;
    UINT Bytes;

    PAGED_CODE();

    if (Size == NULL)
    {
        W32kSetLastError(ERROR_NOACCESS);
        return (UINT)-1;
    }
    W32kEnterUserShared();
    Device = W32kValidateUserHandle(Handle, W32kUserRawDevice);
    if (Device != NULL)
    {
        Info = Device->Info;
        Name = ExAllocatePoolZero(PagedPool, Device->Name.Length + sizeof(WCHAR), W32K_TAG_RAW_DEVICE);
        if (Name != NULL)
            RtlCopyMemory(Name, Device->Name.Buffer, Device->Name.Length);
        Needed = Device->Name.Length / sizeof(WCHAR) + 1;
        if (Command == RIDI_PREPARSEDDATA && Device->Preparsed != NULL)
        {
            ASSERT(Device->PreparsedSize != 0);
            Preparsed = ExAllocatePoolZero(PagedPool, Device->PreparsedSize, W32K_TAG_RAW_DEVICE);
            if (Preparsed != NULL)
                RtlCopyMemory(Preparsed, Device->Preparsed, Device->PreparsedSize);
            PreparsedSize = Device->PreparsedSize;
        }
    }
    W32kLeaveUser();

    if (Device == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return (UINT)-1;
    }
    if (Command != RIDI_DEVICENAME && Command != RIDI_DEVICEINFO && Command != RIDI_PREPARSEDDATA)
        Status = STATUS_INVALID_PARAMETER;
    else if (Name == NULL || (PreparsedSize != 0 && Preparsed == NULL))
        Status = STATUS_NO_MEMORY;
    else if (Size == NULL)
        Status = STATUS_ACCESS_VIOLATION;
    if (!NT_SUCCESS(Status))
    {
        if (Name != NULL)
            ExFreePoolWithTag(Name, W32K_TAG_RAW_DEVICE);
        if (Preparsed != NULL)
            ExFreePoolWithTag(Preparsed, W32K_TAG_RAW_DEVICE);
        W32kSetLastError((Status == STATUS_INVALID_PARAMETER) ? ERROR_INVALID_PARAMETER :
                         (Status == STATUS_NO_MEMORY) ? ERROR_NOT_ENOUGH_MEMORY : ERROR_NOACCESS);
        return (UINT)-1;
    }

    if (Command == RIDI_DEVICEINFO)
        Needed = sizeof(RID_DEVICE_INFO);
    else if (Command == RIDI_PREPARSEDDATA)
        Needed = PreparsedSize;
    Bytes = (Command == RIDI_DEVICENAME) ? Needed * sizeof(WCHAR) : Needed;

    _SEH2_TRY
    {
        ProbeForWrite(Size, sizeof(*Size), sizeof(ULONG));
        Capacity = *Size;
        if (Data == NULL || Capacity < Needed || Needed == 0)
        {
            *Size = Needed;
        }
        else
        {
            ProbeForWrite(Data, Bytes, sizeof(UCHAR));
            if (Command == RIDI_DEVICENAME)
                RtlCopyMemory(Data, Name, Bytes);
            else if (Command == RIDI_PREPARSEDDATA)
                RtlCopyMemory(Data, Preparsed, Bytes);
            else
                RtlCopyMemory(Data, &Info, Bytes);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ExFreePoolWithTag(Name, W32K_TAG_RAW_DEVICE);
    if (Preparsed != NULL)
        ExFreePoolWithTag(Preparsed, W32K_TAG_RAW_DEVICE);

    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return (UINT)-1;
    }
    if (Data == NULL || Needed == 0)
        return 0;
    if (Capacity < Needed)
    {
        W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
        return (UINT)-1;
    }
    return Needed;
}

static
VOID
W32kRawFreeInjection(
    _In_ PW32K_RAW_INJECTION Injection)
{
    PAGED_CODE();

    if (Injection->Usages != NULL)
        ExFreePoolWithTag(Injection->Usages, W32K_TAG_RAW_DEVICE);
    if (Injection->Values != NULL)
        ExFreePoolWithTag(Injection->Values, W32K_TAG_RAW_DEVICE);
    if (Injection->Report != NULL)
        ExFreePoolWithTag(Injection->Report, W32K_TAG_RAW_DEVICE);
    if (Injection->Feature != NULL)
        ExFreePoolWithTag(Injection->Feature, W32K_TAG_RAW_DEVICE);
    if (Injection->FeatureValues != NULL)
        ExFreePoolWithTag(Injection->FeatureValues, W32K_TAG_RAW_DEVICE);
    ExFreePoolWithTag(Injection, W32K_TAG_RAW_DEVICE);
}

/* The preparsed data of the first collection of a report descriptor, in a block of its own */
static
NTSTATUS
W32kRawParseDescriptor(
    _In_reads_bytes_(Length) PUCHAR Descriptor,
    _In_ ULONG Length,
    _Out_ PHIDP_PREPARSED_DATA *Preparsed,
    _Out_ PULONG PreparsedSize,
    _Out_ PHIDP_CAPS Caps)
{
    HIDP_DEVICE_DESC Description;
    PHIDP_COLLECTION_DESC Collection;
    NTSTATUS Status;

    PAGED_CODE();

    *Preparsed = NULL;
    *PreparsedSize = 0;
    RtlZeroMemory(&Description, sizeof(Description));
    Status = HidP_GetCollectionDescription(Descriptor, Length, NonPagedPoolNx, &Description);
    if (!NT_SUCCESS(Status))
        return (Status == STATUS_INSUFFICIENT_RESOURCES || Status == STATUS_NO_MEMORY) ? Status : STATUS_INVALID_PARAMETER;
    /* FIXME: a descriptor of several top-level collections makes one device of the first */
    Collection = (Description.CollectionDescLength != 0) ? &Description.CollectionDesc[0] : NULL;
    if (Collection == NULL || Collection->PreparsedData == NULL || Collection->PreparsedDataLength == 0 ||
        Collection->InputLength == 0)
    {
        HidP_FreeCollectionDescription(&Description);
        return STATUS_INVALID_PARAMETER;
    }
    *Preparsed = ExAllocatePoolZero(PagedPool, Collection->PreparsedDataLength, W32K_TAG_RAW_DEVICE);
    if (*Preparsed == NULL)
    {
        HidP_FreeCollectionDescription(&Description);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlCopyMemory(*Preparsed, Collection->PreparsedData, Collection->PreparsedDataLength);
    *PreparsedSize = Collection->PreparsedDataLength;
    HidP_FreeCollectionDescription(&Description);
    Status = HidP_GetCaps(*Preparsed, Caps);
    if (!NT_SUCCESS(Status) || Caps->InputReportByteLength == 0)
        Status = STATUS_INVALID_PARAMETER;
    else
        Status = STATUS_SUCCESS;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(*Preparsed, W32K_TAG_RAW_DEVICE);
        *Preparsed = NULL;
        *PreparsedSize = 0;
    }
    return Status;
}

/* An injected collection joins the device list as a HID device of the calling process; the caller holds the lock */
static
HANDLE
W32kRawAddInjected(
    _In_ PW32K_PROCESS Injector,
    _In_ const RID_DEVICE_INFO_HID *Hid,
    _In_ PHIDP_PREPARSED_DATA Preparsed,
    _In_ ULONG PreparsedSize,
    _In_ ULONG ReportLength,
    _In_ PW32K_RAW_INJECTION Injection)
{
    PW32K_RAW_DEVICE Device;
    HANDLE Handle;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Preparsed != NULL);
    ASSERT(ReportLength != 0);

    Device = W32kCreateUserObject(W32kUserRawDevice, sizeof(*Device), NULL, &Handle);
    if (Device == NULL)
        return NULL;
    Device->Info.cbSize = sizeof(Device->Info);
    Device->Info.dwType = RIM_TYPEHID;
    Device->Info.hid = *Hid;
    /* FIXME: the device name of an injected collection is not measured; it has an empty name */
    Device->Preparsed = Preparsed;
    Device->PreparsedSize = PreparsedSize;
    Device->ReportLength = ReportLength;
    Device->Injector = Injector;
    Device->Injection = Injection;
    InsertTailList(&W32kRawDevices, &Device->Link);
    W32kRawDeviceCount++;
    W32kNotifyRawDevice(Handle, Hid->usUsagePage, Hid->usUsage, GIDC_ARRIVAL);
    W32kRimDeviceChanged(Device, RIM_DEVICE_CREATED);
    return Handle;
}

static
PW32K_RAW_DEVICE
W32kRawFindInjected(
    _In_opt_ HANDLE Handle)
{
    PW32K_RAW_DEVICE Device;

    ASSERT(W32kIsUserLocked());

    Device = W32kValidateUserHandle(Handle, W32kUserRawDevice);
    if (Device == NULL || Device->Injector == NULL || Device->Injector != W32kGetCurrentProcess())
        return NULL;
    ASSERT(Device->Injection != NULL);
    return Device;
}

static
VOID
W32kRawRemoveInjected(
    _Inout_ PW32K_RAW_DEVICE Device)
{
    PW32K_RAW_INJECTION Injection = Device->Injection;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Device->Injector != NULL);
    ASSERT(Injection != NULL);
    ASSERT(W32kRawDeviceCount != 0);

    RemoveEntryList(&Device->Link);
    W32kRawDeviceCount--;
    W32kNotifyRawDevice(Device->Header.Handle, Device->Info.hid.usUsagePage, Device->Info.hid.usUsage, GIDC_REMOVAL);
    W32kRimDeviceChanged(Device, RIM_DEVICE_DESTROYED);
    Device->Injection = NULL;
    Device->Injector = NULL;
    W32kDestroyUserObject(Device);
    W32kRawFreeInjection(Injection);
}

/* RemoveInjectionDevice for the collections of InitializeGenericHidInjection and InitializeInputDeviceInjection */
BOOLEAN
W32kRemoveRawInjection(
    _In_opt_ HANDLE Handle)
{
    PW32K_RAW_DEVICE Device;

    ASSERT(W32kIsUserLockedExclusive());

    Device = W32kRawFindInjected(Handle);
    if (Device == NULL)
        return FALSE;
    W32kRawRemoveInjected(Device);
    return TRUE;
}

VOID
W32kRawInjectionProcessExit(
    _In_ PW32K_PROCESS W32Process)
{
    PW32K_RAW_DEVICE Device;
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32kRawDriverObject == NULL)
        return;
    for (Link = W32kRawDevices.Flink; Link != &W32kRawDevices; Link = Next)
    {
        Next = Link->Flink;
        Device = CONTAINING_RECORD(Link, W32K_RAW_DEVICE, Link);
        if (Device->Injector == W32Process)
            W32kRawRemoveInjected(Device);
    }
}

static
NTSTATUS
W32kRawCaptureBytes(
    _In_reads_bytes_opt_(Length) const UCHAR *User,
    _In_ ULONG Length,
    _Out_ PUCHAR *Copy)
{
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    *Copy = NULL;
    if (Length == 0)
        return STATUS_SUCCESS;
    if (User == NULL)
        return STATUS_INVALID_PARAMETER;
    *Copy = ExAllocatePoolZero(PagedPool, Length, W32K_TAG_RAW_DEVICE);
    if (*Copy == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    _SEH2_TRY
    {
        ProbeForRead((PVOID)User, Length, sizeof(UCHAR));
        RtlCopyMemory(*Copy, User, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(*Copy, W32K_TAG_RAW_DEVICE);
        *Copy = NULL;
    }
    return Status;
}

static
BOOL
W32kRawReturnHandle(
    _In_ HANDLE Handle,
    _Out_ HANDLE *UserHandle)
{
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForWrite(UserHandle, sizeof(*UserHandle), sizeof(ULONG));
        *UserHandle = Handle;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (NT_SUCCESS(Status))
        return TRUE;
    W32kEnterUserExclusive();
    W32kRemoveRawInjection(Handle);
    W32kLeaveUser();
    W32kSetLastNtError(Status);
    return FALSE;
}

static
BOOL
W32kRawInjectionFailed(
    _In_ NTSTATUS Status,
    _In_opt_ PW32K_RAW_INJECTION Injection,
    _In_opt_ PHIDP_PREPARSED_DATA Preparsed)
{
    PAGED_CODE();

    if (Injection != NULL)
        W32kRawFreeInjection(Injection);
    if (Preparsed != NULL)
        ExFreePoolWithTag(Preparsed, W32K_TAG_RAW_DEVICE);
    W32kSetLastNtError(Status);
    return FALSE;
}

/* InitializeGenericHidInjection: a HID collection from a report descriptor, whose input reports InjectGenericHidInput gives */
BOOL
APIENTRY
NtUserInitializeGenericHidInjection(
    _In_ const RIMIDE_GENERIC_HID_DEVICE_PROPERTIES *UserProperties,
    _Out_ HANDLE *UserHandle)
{
    RIMIDE_GENERIC_HID_DEVICE_PROPERTIES Properties;
    PHIDP_PREPARSED_DATA Preparsed = NULL;
    PW32K_RAW_INJECTION Injection;
    RID_DEVICE_INFO_HID Hid;
    PUCHAR Descriptor = NULL;
    HIDP_CAPS Caps;
    HANDLE Handle;
    ULONG PreparsedSize;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserProperties == NULL || UserHandle == NULL)
        return W32kRawInjectionFailed(STATUS_INVALID_PARAMETER, NULL, NULL);
    _SEH2_TRY
    {
        ProbeForRead((PVOID)UserProperties, sizeof(*UserProperties), sizeof(ULONG));
        Properties = *UserProperties;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return W32kRawInjectionFailed(Status, NULL, NULL);
    if (Properties.ReportDescriptorLength == 0)
        return W32kRawInjectionFailed(STATUS_INVALID_PARAMETER, NULL, NULL);
    Injection = ExAllocatePoolZero(PagedPool, sizeof(*Injection), W32K_TAG_RAW_DEVICE);
    if (Injection == NULL)
        return W32kRawInjectionFailed(STATUS_INSUFFICIENT_RESOURCES, NULL, NULL);
    Injection->ContainerId = Properties.ContainerID;
    Injection->Parent = Properties.DeviceParent;
    Injection->FeatureLength = Properties.FeatureReportLength;
    Status = W32kRawCaptureBytes(Properties.FeatureReport, Properties.FeatureReportLength, &Injection->Feature);
    if (NT_SUCCESS(Status))
        Status = W32kRawCaptureBytes(Properties.ReportDescriptor, Properties.ReportDescriptorLength, &Descriptor);
    if (NT_SUCCESS(Status))
        Status = W32kRawParseDescriptor(Descriptor, Properties.ReportDescriptorLength, &Preparsed, &PreparsedSize, &Caps);
    if (Descriptor != NULL)
        ExFreePoolWithTag(Descriptor, W32K_TAG_RAW_DEVICE);
    if (!NT_SUCCESS(Status))
        return W32kRawInjectionFailed(Status, Injection, NULL);

    RtlZeroMemory(&Hid, sizeof(Hid));
    Hid.dwVendorId = Properties.VendorID;
    Hid.dwProductId = Properties.ProductID;
    Hid.dwVersionNumber = Properties.VersionNumber;
    Hid.usUsagePage = Caps.UsagePage;
    Hid.usUsage = Caps.Usage;
    /* FIXME: the injected collection has no device object: HidD_GetFeature and hid.dll cannot open it, so its feature report is only kept */
    W32kEnterUserExclusive();
    Handle = W32kRawDriverObject != NULL ?
             W32kRawAddInjected(W32kGetCurrentProcess(), &Hid, Preparsed, PreparsedSize, Caps.InputReportByteLength,
                                Injection) : NULL;
    W32kLeaveUser();
    if (Handle == NULL)
        return W32kRawInjectionFailed(STATUS_INSUFFICIENT_RESOURCES, Injection, Preparsed);
    return W32kRawReturnHandle(Handle, UserHandle);
}

/* InjectGenericHidInput: the reports reach the processes registered for the collection as WM_INPUT */
BOOL
APIENTRY
NtUserInjectGenericHidInput(
    _In_ HANDLE Handle,
    _In_reads_bytes_(Length) const UCHAR *UserReport,
    _In_ ULONG Length)
{
    PW32K_RAW_DEVICE Device;
    PRAWHID Hid;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG ReportLength;

    PAGED_CODE();

    W32kEnterUserShared();
    Device = W32kRawFindInjected(Handle);
    ReportLength = (Device != NULL) ? Device->ReportLength : 0;
    W32kLeaveUser();
    if (Device == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    /* FIXME: the last error of a length that is not a whole number of reports is not measured */
    if (UserReport == NULL || Length == 0 || Length % ReportLength != 0 ||
        Length > MAXULONG - FIELD_OFFSET(RAWHID, bRawData))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Hid = ExAllocatePoolZero(PagedPool, FIELD_OFFSET(RAWHID, bRawData) + Length, W32K_TAG_RAW_DEVICE);
    if (Hid == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForRead((PVOID)UserReport, Length, sizeof(UCHAR));
        RtlCopyMemory(Hid->bRawData, UserReport, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Hid, W32K_TAG_RAW_DEVICE);
        W32kSetLastNtError(Status);
        return FALSE;
    }
    Hid->dwSizeHid = ReportLength;
    Hid->dwCount = Length / ReportLength;

    W32kEnterUserExclusive();
    Device = W32kRawFindInjected(Handle);
    if (Device != NULL)
    {
        ASSERT(Device->ReportLength == ReportLength);
        W32kDeliverRawHid(Device->Info.hid.usUsagePage, Device->Info.hid.usUsage, Device->Header.Handle, Hid,
                          FIELD_OFFSET(RAWHID, bRawData) + Length, W32kGetTickCount());
    }
    W32kLeaveUser();
    ExFreePoolWithTag(Hid, W32K_TAG_RAW_DEVICE);
    if (Device == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    return TRUE;
}

#define W32K_HID_ITEM_USAGE_PAGE        0x04
#define W32K_HID_ITEM_LOGICAL_MINIMUM   0x14
#define W32K_HID_ITEM_LOGICAL_MAXIMUM   0x24
#define W32K_HID_ITEM_PHYSICAL_MINIMUM  0x34
#define W32K_HID_ITEM_PHYSICAL_MAXIMUM  0x44
#define W32K_HID_ITEM_UNIT_EXPONENT     0x54
#define W32K_HID_ITEM_UNIT              0x64
#define W32K_HID_ITEM_REPORT_SIZE       0x74
#define W32K_HID_ITEM_REPORT_COUNT      0x94
#define W32K_HID_ITEM_USAGE             0x08
#define W32K_HID_ITEM_INPUT             0x80
#define W32K_HID_ITEM_COLLECTION        0xA0
#define W32K_HID_ITEM_END_COLLECTION    0xC0
#define W32K_HID_COLLECTION_APPLICATION 0x01
#define W32K_HID_COLLECTION_LOGICAL     0x02
#define W32K_HID_INPUT_VARIABLE         0x02
#define W32K_HID_ITEM_BYTES             5
#define W32K_HID_FIELD_ITEMS            11
#define W32K_INJECTION_MAX_USAGES       256

typedef struct _W32K_HID_WRITER
{
    PUCHAR Buffer;
    ULONG Length;
    ULONG Capacity;
} W32K_HID_WRITER, *PW32K_HID_WRITER;

/* One short item: the prefix carries the size code, 0, 1, 2 or 4 data bytes in little-endian order */
static
VOID
W32kHidItem(
    _Inout_ PW32K_HID_WRITER Writer,
    _In_ UCHAR Prefix,
    _In_ LONG Value,
    _In_ BOOLEAN Signed)
{
    ULONG Size;
    ULONG Index;

    if (Signed)
        Size = (Value >= -128 && Value <= 127) ? 1 : (Value >= -32768 && Value <= 32767) ? 2 : 4;
    else
        Size = ((ULONG)Value <= 0xFF) ? 1 : ((ULONG)Value <= 0xFFFF) ? 2 : 4;
    ASSERT(Writer->Length + 1 + Size <= Writer->Capacity);
    Writer->Buffer[Writer->Length++] = Prefix | (UCHAR)((Size == 4) ? 3 : Size);
    for (Index = 0; Index < Size; Index++)
        Writer->Buffer[Writer->Length++] = (UCHAR)((ULONG)Value >> (8 * Index));
}

static
VOID
W32kHidEndCollection(
    _Inout_ PW32K_HID_WRITER Writer)
{
    ASSERT(Writer->Length < Writer->Capacity);
    Writer->Buffer[Writer->Length++] = W32K_HID_ITEM_END_COLLECTION;
}

static
ULONG
W32kHidFieldBits(
    _In_ const USAGE_PROPERTIES *Usage)
{
    ULONG Bits = 1;

    ASSERT(Usage->logicalMinimum <= Usage->logicalMaximum);

    if (Usage->logicalMinimum >= 0)
    {
        while (Bits < 32 && ((ULONG)Usage->logicalMaximum >> Bits) != 0)
            Bits++;
        return Bits;
    }
    Bits = 2;
    while (Bits < 32 && (Usage->logicalMinimum < -(LONG)(1UL << (Bits - 1)) ||
                         Usage->logicalMaximum > (LONG)((1UL << (Bits - 1)) - 1)))
        Bits++;
    return Bits;
}

/* A usage the next one nests under is a logical collection; the others are input fields */
static
BOOLEAN
W32kInjectionIsCollection(
    _In_ const USAGE_PROPERTIES *Usages,
    _In_ ULONG Count,
    _In_ ULONG Index)
{
    ASSERT(Index < Count);

    return Index + 1 < Count && Usages[Index + 1].level > Usages[Index].level;
}

static
ULONG
W32kInjectionFieldCount(
    _In_ const USAGE_PROPERTIES *Usage)
{
    return max(Usage->count, 1);
}

static
BOOLEAN
W32kCheckInjectionUsages(
    _In_reads_(Count) const USAGE_PROPERTIES *Usages,
    _In_ ULONG Count)
{
    ULONG Index;

    if (Count == 0 || Count > W32K_INJECTION_MAX_USAGES || Usages[0].level != 0)
        return FALSE;
    for (Index = 0; Index < Count; Index++)
    {
        if (Usages[Index].logicalMinimum > Usages[Index].logicalMaximum)
            return FALSE;
        if (Index + 1 < Count && Usages[Index + 1].level > Usages[Index].level + 1)
            return FALSE;
    }
    return !W32kInjectionIsCollection(Usages, Count, Count - 1);
}

/* FIXME: the report layout an input injection device builds from its usages is not measured: one input report without an ID, the fields in the order given */
static
NTSTATUS
W32kBuildInjectionDescriptor(
    _In_ USHORT Page,
    _In_ USHORT Collection,
    _In_reads_(Count) const USAGE_PROPERTIES *Usages,
    _In_ ULONG Count,
    _Out_ PUCHAR *Descriptor,
    _Out_ PULONG Length)
{
    W32K_HID_WRITER Writer;
    const USAGE_PROPERTIES *Usage;
    ULONG Depth = 0;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kCheckInjectionUsages(Usages, Count));

    Writer.Capacity = (Count + 2) * W32K_HID_FIELD_ITEMS * W32K_HID_ITEM_BYTES;
    Writer.Length = 0;
    Writer.Buffer = ExAllocatePoolZero(PagedPool, Writer.Capacity, W32K_TAG_RAW_DEVICE);
    if (Writer.Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    W32kHidItem(&Writer, W32K_HID_ITEM_USAGE_PAGE, Page, FALSE);
    W32kHidItem(&Writer, W32K_HID_ITEM_USAGE, Collection, FALSE);
    W32kHidItem(&Writer, W32K_HID_ITEM_COLLECTION, W32K_HID_COLLECTION_APPLICATION, FALSE);
    for (Index = 0; Index < Count; Index++)
    {
        Usage = &Usages[Index];
        while (Depth > Usage->level)
        {
            W32kHidEndCollection(&Writer);
            Depth--;
        }
        ASSERT(Depth == Usage->level);
        W32kHidItem(&Writer, W32K_HID_ITEM_USAGE_PAGE, Usage->page, FALSE);
        W32kHidItem(&Writer, W32K_HID_ITEM_USAGE, Usage->usage, FALSE);
        if (W32kInjectionIsCollection(Usages, Count, Index))
        {
            W32kHidItem(&Writer, W32K_HID_ITEM_COLLECTION, W32K_HID_COLLECTION_LOGICAL, FALSE);
            Depth++;
            continue;
        }
        W32kHidItem(&Writer, W32K_HID_ITEM_LOGICAL_MINIMUM, Usage->logicalMinimum, TRUE);
        W32kHidItem(&Writer, W32K_HID_ITEM_LOGICAL_MAXIMUM, Usage->logicalMaximum, TRUE);
        W32kHidItem(&Writer, W32K_HID_ITEM_PHYSICAL_MINIMUM, Usage->physicalMinimum, TRUE);
        W32kHidItem(&Writer, W32K_HID_ITEM_PHYSICAL_MAXIMUM, Usage->physicalMaximum, TRUE);
        W32kHidItem(&Writer, W32K_HID_ITEM_UNIT, Usage->unit, FALSE);
        W32kHidItem(&Writer, W32K_HID_ITEM_UNIT_EXPONENT, Usage->exponent, FALSE);
        W32kHidItem(&Writer, W32K_HID_ITEM_REPORT_SIZE, (LONG)W32kHidFieldBits(Usage), FALSE);
        W32kHidItem(&Writer, W32K_HID_ITEM_REPORT_COUNT, (LONG)W32kInjectionFieldCount(Usage), FALSE);
        W32kHidItem(&Writer, W32K_HID_ITEM_INPUT, W32K_HID_INPUT_VARIABLE, FALSE);
    }
    while (Depth > 0)
    {
        W32kHidEndCollection(&Writer);
        Depth--;
    }
    W32kHidEndCollection(&Writer);
    *Descriptor = Writer.Buffer;
    *Length = Writer.Length;
    return STATUS_SUCCESS;
}

/* The input report from the values the device holds: every field is rewritten, so a value not injected keeps its last one */
static
NTSTATUS
W32kComposeInjectionReport(
    _In_ PW32K_RAW_DEVICE Device)
{
    PW32K_RAW_INJECTION Injection = Device->Injection;
    const USAGE_PROPERTIES *Usage;
    UCHAR Packed[sizeof(LONG) * MAXUCHAR];
    PCHAR Report;
    NTSTATUS Status;
    ULONG Offset = 0;
    ULONG Fields;
    ULONG Bits;
    ULONG Mask;
    ULONG Index;
    ULONG Field;
    ULONG Bit;
    ULONG One;
    USAGE UsageId;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Injection != NULL);
    ASSERT(Injection->Report != NULL);

    Report = (PCHAR)Injection->Report->bRawData;
    Status = HidP_InitializeReportForID(HidP_Input, 0, Device->Preparsed, Report, Device->ReportLength);
    for (Index = 0; NT_SUCCESS(Status) && Index < Injection->UsageCount; Index++)
    {
        Usage = &Injection->Usages[Index];
        if (W32kInjectionIsCollection(Injection->Usages, Injection->UsageCount, Index))
            continue;
        Fields = W32kInjectionFieldCount(Usage);
        Bits = W32kHidFieldBits(Usage);
        Mask = (Bits == 32) ? MAXULONG : ((1UL << Bits) - 1);
        if (Fields == 1 && Bits == 1 && Usage->logicalMinimum == 0)
        {
            /* The report starts cleared: a one-bit field of the button kind needs a call only when it is set */
            One = 1;
            UsageId = Usage->usage;
            if (Injection->Values[Offset] != 0)
            {
                Status = HidP_SetUsages(HidP_Input, Usage->page, 0, &UsageId, &One, Device->Preparsed, Report,
                                        Device->ReportLength);
                if (Status == HIDP_STATUS_USAGE_NOT_FOUND)
                    Status = HidP_SetUsageValue(HidP_Input, Usage->page, 0, Usage->usage, 1, Device->Preparsed, Report,
                                                Device->ReportLength);
            }
        }
        else if (Fields == 1)
        {
            Status = HidP_SetUsageValue(HidP_Input, Usage->page, 0, Usage->usage, (ULONG)Injection->Values[Offset] & Mask,
                                        Device->Preparsed, Report, Device->ReportLength);
        }
        else
        {
            RtlZeroMemory(Packed, sizeof(Packed));
            for (Field = 0; Field < Fields; Field++)
            {
                for (Bit = 0; Bit < Bits; Bit++)
                {
                    if (((ULONG)Injection->Values[Offset + Field] >> Bit) & 1)
                        Packed[(Field * Bits + Bit) / 8] |= (UCHAR)(1 << ((Field * Bits + Bit) % 8));
                }
            }
            Status = HidP_SetUsageValueArray(HidP_Input, Usage->page, 0, Usage->usage, (PCHAR)Packed,
                                             (USHORT)((Fields * Bits + 7) / 8), Device->Preparsed, Report,
                                             Device->ReportLength);
        }
        Offset += Fields;
    }
    return NT_SUCCESS(Status) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

/* InitializeInputDeviceInjection: a HID collection described by its usages; InjectDeviceInput sets their values */
BOOL
APIENTRY
NtUserInitializeInputDeviceInjection(
    _In_ USHORT Page,
    _In_ USHORT Collection,
    _In_reads_(Count) const USAGE_PROPERTIES *UserUsages,
    _In_ ULONG Count,
    _In_opt_ HMONITOR Monitor,
    _In_ DWORD VisualMode,
    _Out_ HANDLE *UserHandle)
{
    PHIDP_PREPARSED_DATA Preparsed = NULL;
    PW32K_RAW_INJECTION Injection;
    RID_DEVICE_INFO_HID Hid;
    PUCHAR Descriptor = NULL;
    HIDP_CAPS Caps;
    HANDLE Handle = NULL;
    ULONG PreparsedSize;
    ULONG DescriptorLength;
    ULONG Values = 0;
    ULONG Index;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserUsages == NULL || UserHandle == NULL || Count == 0 || Count > W32K_INJECTION_MAX_USAGES)
        return W32kRawInjectionFailed(STATUS_INVALID_PARAMETER, NULL, NULL);
    Injection = ExAllocatePoolZero(PagedPool, sizeof(*Injection), W32K_TAG_RAW_DEVICE);
    if (Injection != NULL)
        Injection->Usages = ExAllocatePoolZero(PagedPool, Count * sizeof(USAGE_PROPERTIES), W32K_TAG_RAW_DEVICE);
    if (Injection == NULL || Injection->Usages == NULL)
        return W32kRawInjectionFailed(STATUS_INSUFFICIENT_RESOURCES, Injection, NULL);
    _SEH2_TRY
    {
        ProbeForRead((PVOID)UserUsages, Count * sizeof(USAGE_PROPERTIES), sizeof(ULONG));
        RtlCopyMemory(Injection->Usages, UserUsages, Count * sizeof(USAGE_PROPERTIES));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return W32kRawInjectionFailed(Status, Injection, NULL);
    Injection->UsageCount = Count;
    if (!W32kCheckInjectionUsages(Injection->Usages, Count))
        return W32kRawInjectionFailed(STATUS_INVALID_PARAMETER, Injection, NULL);
    for (Index = 0; Index < Count; Index++)
    {
        if (!W32kInjectionIsCollection(Injection->Usages, Count, Index))
            Values += W32kInjectionFieldCount(&Injection->Usages[Index]);
    }
    Injection->Values = ExAllocatePoolZero(PagedPool, Values * sizeof(LONG), W32K_TAG_RAW_DEVICE);
    if (Injection->Values == NULL)
        return W32kRawInjectionFailed(STATUS_INSUFFICIENT_RESOURCES, Injection, NULL);
    Status = W32kBuildInjectionDescriptor(Page, Collection, Injection->Usages, Count, &Descriptor, &DescriptorLength);
    if (NT_SUCCESS(Status))
    {
        Status = W32kRawParseDescriptor(Descriptor, DescriptorLength, &Preparsed, &PreparsedSize, &Caps);
        ExFreePoolWithTag(Descriptor, W32K_TAG_RAW_DEVICE);
    }
    if (!NT_SUCCESS(Status))
        return W32kRawInjectionFailed(Status, Injection, NULL);
    Injection->Report = ExAllocatePoolZero(PagedPool, FIELD_OFFSET(RAWHID, bRawData) + Caps.InputReportByteLength,
                                           W32K_TAG_RAW_DEVICE);
    if (Injection->Report == NULL)
        return W32kRawInjectionFailed(STATUS_INSUFFICIENT_RESOURCES, Injection, Preparsed);
    Injection->Report->dwSizeHid = Caps.InputReportByteLength;
    Injection->Report->dwCount = 1;
    Injection->Monitor = Monitor;
    /* TODO: the pointer feedback of VisualMode and the monitor mapping once the digitizer input path is written */
    Injection->VisualMode = VisualMode;

    RtlZeroMemory(&Hid, sizeof(Hid));
    Hid.usUsagePage = Caps.UsagePage;
    Hid.usUsage = Caps.Usage;
    W32kEnterUserExclusive();
    if (Monitor != NULL && W32kValidateUserHandle(Monitor, W32kUserMonitor) == NULL)
        Status = STATUS_INVALID_PARAMETER;
    else if (W32kRawDriverObject != NULL)
        Handle = W32kRawAddInjected(W32kGetCurrentProcess(), &Hid, Preparsed, PreparsedSize, Caps.InputReportByteLength,
                                    Injection);
    W32kLeaveUser();
    if (Handle == NULL)
        return W32kRawInjectionFailed(NT_SUCCESS(Status) ? STATUS_INSUFFICIENT_RESOURCES : Status, Injection, Preparsed);
    return W32kRawReturnHandle(Handle, UserHandle);
}

static
NTSTATUS
W32kCaptureInjectionValues(
    _In_reads_(Count) const INPUT_INJECTION_VALUE *UserValues,
    _In_ UINT32 Count,
    _Out_ PINPUT_INJECTION_VALUE *Values)
{
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    *Values = NULL;
    if (UserValues == NULL || Count == 0 || Count > W32K_INJECTION_MAX_USAGES * MAXUCHAR)
        return STATUS_INVALID_PARAMETER;
    *Values = ExAllocatePoolZero(PagedPool, Count * sizeof(INPUT_INJECTION_VALUE), W32K_TAG_RAW_DEVICE);
    if (*Values == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    _SEH2_TRY
    {
        ProbeForRead((PVOID)UserValues, Count * sizeof(INPUT_INJECTION_VALUE), sizeof(ULONG));
        RtlCopyMemory(*Values, UserValues, Count * sizeof(INPUT_INJECTION_VALUE));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(*Values, W32K_TAG_RAW_DEVICE);
        *Values = NULL;
    }
    return Status;
}

/* The slot of one injected value among the fields of the device, or MAXULONG */
static
ULONG
W32kInjectionValueSlot(
    _In_ const W32K_RAW_INJECTION *Injection,
    _In_ const INPUT_INJECTION_VALUE *Value)
{
    const USAGE_PROPERTIES *Usage;
    ULONG Offset = 0;
    ULONG Index;

    for (Index = 0; Index < Injection->UsageCount; Index++)
    {
        Usage = &Injection->Usages[Index];
        if (W32kInjectionIsCollection(Injection->Usages, Injection->UsageCount, Index))
            continue;
        if (Usage->page == Value->page && Usage->usage == Value->usage)
        {
            if (Value->index >= W32kInjectionFieldCount(Usage) || Value->value < Usage->logicalMinimum ||
                Value->value > Usage->logicalMaximum)
                return MAXULONG;
            return Offset + Value->index;
        }
        Offset += W32kInjectionFieldCount(Usage);
    }
    return MAXULONG;
}

/* InjectDeviceInput: the values change the fields of the device; its whole input report reaches the registered processes */
BOOL
APIENTRY
NtUserInjectDeviceInput(
    _In_ HANDLE Handle,
    _In_reads_(Count) const INPUT_INJECTION_VALUE *UserValues,
    _In_ UINT32 Count)
{
    PINPUT_INJECTION_VALUE Values;
    PW32K_RAW_INJECTION Injection;
    PW32K_RAW_DEVICE Device;
    NTSTATUS Status;
    ULONG Slot;
    UINT32 Index;

    PAGED_CODE();

    Status = W32kCaptureInjectionValues(UserValues, Count, &Values);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Device = W32kRawFindInjected(Handle);
    Injection = (Device != NULL) ? Device->Injection : NULL;
    if (Injection == NULL)
        Status = STATUS_INVALID_HANDLE;
    else if (Injection->Values == NULL)
        Status = STATUS_INVALID_DEVICE_REQUEST;
    for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
    {
        if (W32kInjectionValueSlot(Injection, &Values[Index]) == MAXULONG)
            Status = STATUS_INVALID_PARAMETER;
    }
    for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
    {
        Slot = W32kInjectionValueSlot(Injection, &Values[Index]);
        ASSERT(Slot != MAXULONG);
        Injection->Values[Slot] = Values[Index].value;
    }
    if (NT_SUCCESS(Status))
        Status = W32kComposeInjectionReport(Device);
    if (NT_SUCCESS(Status))
    {
        /* TODO: the reports of a digitizer collection become pointer input */
        W32kDeliverRawHid(Device->Info.hid.usUsagePage, Device->Info.hid.usUsage, Device->Header.Handle,
                          Injection->Report, FIELD_OFFSET(RAWHID, bRawData) + Device->ReportLength, W32kGetTickCount());
    }
    W32kLeaveUser();
    ExFreePoolWithTag(Values, W32K_TAG_RAW_DEVICE);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

/* SetFeatureReportResponse: the values the device answers a feature request with */
BOOL
APIENTRY
NtUserSetFeatureReportResponse(
    _In_ HANDLE Handle,
    _In_reads_(Count) const INPUT_INJECTION_VALUE *UserValues,
    _In_ UINT32 Count)
{
    PINPUT_INJECTION_VALUE Values;
    PINPUT_INJECTION_VALUE Previous = NULL;
    PW32K_RAW_DEVICE Device;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kCaptureInjectionValues(UserValues, Count, &Values);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Device = W32kRawFindInjected(Handle);
    if (Device == NULL)
    {
        Status = STATUS_INVALID_HANDLE;
    }
    else
    {
        /* FIXME: no consumer reads the feature answer: the injected collection has no device object */
        Previous = Device->Injection->FeatureValues;
        Device->Injection->FeatureValues = Values;
        Device->Injection->FeatureValueCount = Count;
        Values = NULL;
    }
    W32kLeaveUser();
    if (Previous != NULL)
        ExFreePoolWithTag(Previous, W32K_TAG_RAW_DEVICE);
    if (Values != NULL)
        ExFreePoolWithTag(Values, W32K_TAG_RAW_DEVICE);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

VOID
W32kForEachRawDevice(
    _In_ PW32K_RAW_DEVICE_VISIT Visit,
    _In_opt_ PVOID Context)
{
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLocked());

    if (W32kRawDriverObject == NULL)
        return;
    for (Link = W32kRawDevices.Flink; Link != &W32kRawDevices; Link = Link->Flink)
        Visit(CONTAINING_RECORD(Link, W32K_RAW_DEVICE, Link), Context);
}

/* The path after its \??\ or \\?\ prefix, which name the same device */
static
BOOLEAN
W32kRawPathTail(
    _In_ PCUNICODE_STRING Name,
    _Out_ PUNICODE_STRING Tail)
{
    static const WCHAR DosPrefix[] = W32K_RAW_DOS_PREFIX;
    static const WCHAR Win32Prefix[] = W32K_RAW_WIN32_PREFIX;
    const USHORT Prefix = sizeof(Win32Prefix) - sizeof(WCHAR);

    C_ASSERT(sizeof(DosPrefix) == sizeof(Win32Prefix));
    ASSERT(!(Name->Length & 1));

    if (Name->Length <= Prefix)
        return FALSE;
    if (!RtlEqualMemory(Name->Buffer, DosPrefix, Prefix) && !RtlEqualMemory(Name->Buffer, Win32Prefix, Prefix))
        return FALSE;
    Tail->Buffer = Name->Buffer + Prefix / sizeof(WCHAR);
    Tail->Length = Tail->MaximumLength = Name->Length - Prefix;
    return TRUE;
}

BOOLEAN
W32kRawDeviceHasName(
    _In_ const W32K_RAW_DEVICE *Device,
    _In_ PCUNICODE_STRING Name)
{
    UNICODE_STRING Candidate;
    UNICODE_STRING Tail;

    if (!W32kRawPathTail(Name, &Tail) || !W32kRawPathTail(&Device->Name, &Candidate))
        return FALSE;
    return RtlEqualUnicodeString(&Candidate, &Tail, TRUE);
}

PW32K_RAW_DEVICE
W32kFindRawDeviceByName(
    _In_ PCUNICODE_STRING Name)
{
    PW32K_RAW_DEVICE Device;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLocked());

    if (W32kRawDriverObject == NULL)
        return NULL;
    for (Link = W32kRawDevices.Flink; Link != &W32kRawDevices; Link = Link->Flink)
    {
        Device = CONTAINING_RECORD(Link, W32K_RAW_DEVICE, Link);
        if (W32kRawDeviceHasName(Device, Name))
            return Device;
    }
    return NULL;
}

/* FIXME: the caller Windows lets wake the raw input thread is not measured; SeTcbPrivilege stands in */
BOOL
APIENTRY
NtUserWakeRITForShutdown(VOID)
{
    PW32K_RAW_SIGNALS Signals;

    PAGED_CODE();

    if (!SeSinglePrivilegeCheck(SeExports->SeTcbPrivilege, UserMode))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserShared();
    Signals = W32kRawSignals;
    W32kLeaveUser();
    if (Signals == NULL)
        return TRUE;
    ExAcquireFastMutex(&Signals->Lock);
    WriteRelease(&Signals->Shutdown, TRUE);
    KeSetEvent(&Signals->Changed, IO_NO_INCREMENT, FALSE);
    ExReleaseFastMutex(&Signals->Lock);
    return TRUE;
}
