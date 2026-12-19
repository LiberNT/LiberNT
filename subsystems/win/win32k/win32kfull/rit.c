/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The raw input thread: the keyboard and mouse devices, their input and the device services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include <initguid.h>
#include <ntddkbd.h>
#include <ntddmou.h>
#include <wdmguid.h>

#define NDEBUG
#include <debug.h>

#define W32K_RAW_READ_RECORDS 16
#define W32K_RAW_MAX_READERS (MAXIMUM_WAIT_OBJECTS - 1)
#define W32K_RAW_DOS_PREFIX L"\\??\\"
#define W32K_RAW_WIN32_PREFIX L"\\\\?\\"

typedef struct _W32K_RAW_DEVICE
{
    W32K_USER_OBJECT Header;
    LIST_ENTRY Link;
    RID_DEVICE_INFO Info;
    UNICODE_STRING Name;
} W32K_RAW_DEVICE, *PW32K_RAW_DEVICE;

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

typedef struct _W32K_RAW_SIGNALS
{
    KEVENT Changed;
    FAST_MUTEX Lock;
    LIST_ENTRY Changes;
} W32K_RAW_SIGNALS, *PW32K_RAW_SIGNALS;

static PDRIVER_OBJECT W32kRawDriverObject;
/* The devices that have a handle, guarded by the user lock */
static LIST_ENTRY W32kRawDevices;
static ULONG W32kRawDeviceCount;
static PW32K_RAW_SIGNALS W32kRawSignals;
static LONG W32kRawThreadStarted;

static
VOID
NTAPI
W32kRawDeviceCleanup(
    _Inout_ PW32K_USER_OBJECT Object)
{
    PW32K_RAW_DEVICE Device = (PW32K_RAW_DEVICE)Object;

    if (Device->Name.Buffer != NULL)
        ExFreePoolWithTag(Device->Name.Buffer, W32K_TAG_RAW_DEVICE);
    Device->Name.Buffer = NULL;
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
USHORT
W32kRawDeviceUsage(
    _In_ DWORD Type)
{
    ASSERT(Type == RIM_TYPEKEYBOARD || Type == RIM_TYPEMOUSE);

    return (Type == RIM_TYPEKEYBOARD) ? W32K_RAW_USAGE_KEYBOARD : W32K_RAW_USAGE_MOUSE;
}

static
BOOLEAN
W32kRegistrationCovers(
    _In_ const RAWINPUTDEVICE *Registration,
    _In_ USHORT Usage)
{
    if (Registration->usUsagePage != W32K_RAW_USAGE_PAGE_GENERIC)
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

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Registration->dwFlags & RIDEV_DEVNOTIFY);

    if (Queue == NULL)
        return;
    for (Link = W32kRawDevices.Flink; Link != &W32kRawDevices; Link = Link->Flink)
    {
        Device = CONTAINING_RECORD(Link, W32K_RAW_DEVICE, Link);
        if (W32kRegistrationCovers(Registration, W32kRawDeviceUsage(Device->Info.dwType)))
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
    PW32K_RAW_SIGNALS Signals = W32kRawSignals;
    PW32K_RAW_CHANGE Change;
    BOOLEAN Arrival;

    PAGED_CODE();
    ASSERT(Signals != NULL);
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
    Change->Type = (DWORD)(ULONG_PTR)Context;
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

static
VOID
W32kRawQueryInfo(
    _Inout_ PW32K_RAW_READER Reader,
    _In_ DWORD Type,
    _Out_ PRID_DEVICE_INFO Info)
{
    KEYBOARD_ATTRIBUTES Keyboard;
    MOUSE_ATTRIBUTES Mouse;
    NTSTATUS Status;

    PAGED_CODE();

    RtlZeroMemory(Info, sizeof(*Info));
    Info->cbSize = sizeof(*Info);
    Info->dwType = Type;
    if (Type == RIM_TYPEKEYBOARD)
    {
        RtlZeroMemory(&Keyboard, sizeof(Keyboard));
        Status = ZwDeviceIoControlFile(Reader->File, Reader->EventHandle, NULL, NULL, &Reader->Iosb,
                                       IOCTL_KEYBOARD_QUERY_ATTRIBUTES, NULL, 0, &Keyboard, sizeof(Keyboard));
        if (!NT_SUCCESS(W32kRawWait(Reader, Status)))
            return;
        Info->keyboard.dwType = Keyboard.KeyboardIdentifier.Type;
        Info->keyboard.dwSubType = Keyboard.KeyboardIdentifier.Subtype;
        Info->keyboard.dwKeyboardMode = Keyboard.KeyboardMode;
        Info->keyboard.dwNumberOfFunctionKeys = Keyboard.NumberOfFunctionKeys;
        Info->keyboard.dwNumberOfIndicators = Keyboard.NumberOfIndicators;
        Info->keyboard.dwNumberOfKeysTotal = Keyboard.NumberOfKeysTotal;
        return;
    }
    RtlZeroMemory(&Mouse, sizeof(Mouse));
    Status = ZwDeviceIoControlFile(Reader->File, Reader->EventHandle, NULL, NULL, &Reader->Iosb,
                                   IOCTL_MOUSE_QUERY_ATTRIBUTES, NULL, 0, &Mouse, sizeof(Mouse));
    if (!NT_SUCCESS(W32kRawWait(Reader, Status)))
        return;
    Info->mouse.dwId = Mouse.MouseIdentifier;
    Info->mouse.dwNumberOfButtons = Mouse.NumberOfButtons;
    Info->mouse.dwSampleRate = Mouse.SampleRate;
    /* TODO: the horizontal wheel of HID mice */
    Info->mouse.fHasHorizontalWheel = FALSE;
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
        Usage = W32kRawDeviceUsage(Device->Info.dwType);
        RemoveEntryList(&Device->Link);
        W32kRawDeviceCount--;
        W32kNotifyRawDevice(Device->Header.Handle, Usage, GIDC_REMOVAL);
        W32kDestroyUserObject(Device);
        W32kLeaveUser();
    }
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
    PW32K_RAW_READER Reader;
    PW32K_RAW_DEVICE Device;
    RID_DEVICE_INFO Info;
    UNICODE_STRING Name;
    HANDLE Handle;
    NTSTATUS Status;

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
    W32kRawQueryInfo(Reader, Change->Type, &Info);
    if (!W32kRawDeviceName(&Change->SymbolicLink, &Name))
    {
        W32kRawCloseReader(Reader);
        return;
    }

    W32kEnterUserExclusive();
    Device = W32kCreateUserObject(W32kUserRawDevice, sizeof(*Device), NULL, &Handle);
    if (Device != NULL)
    {
        Device->Info = Info;
        Device->Name = Name;
        InsertTailList(&W32kRawDevices, &Device->Link);
        W32kRawDeviceCount++;
        Reader->Device = Device;
        W32kNotifyRawDevice(Handle, W32kRawDeviceUsage(Info.dwType), GIDC_ARRIVAL);
    }
    W32kLeaveUser();
    if (Device == NULL)
    {
        ExFreePoolWithTag(Name.Buffer, W32K_TAG_RAW_DEVICE);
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
        /* TODO: the E1 sequences of the Pause key */
        return;
    RtlZeroMemory(&Key, sizeof(Key));
    Key.wScan = Data->MakeCode;
    Key.dwFlags = KEYEVENTF_SCANCODE;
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
    ASSERT(Bytes <= sizeof(Reader->Buffer));
    Count = (ULONG)(Bytes / ((Device->Info.dwType == RIM_TYPEKEYBOARD) ? sizeof(KEYBOARD_INPUT_DATA) :
                                                                         sizeof(MOUSE_INPUT_DATA)));
    ASSERT(Count <= W32K_RAW_READ_RECORDS);

    W32kEnterUserExclusive();
    Previous = W32kRawFollowInputDesktop(W32Thread);
    for (Index = 0; Index < Count; Index++)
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
            W32kRawOpenDevice(Readers, ReaderCount, Change);
        else if (Reader != NULL)
            W32kRawCloseReader(Reader);
        ExFreePoolWithTag(Change, W32K_TAG_RAW_DEVICE);
        ReaderCount = 0;
        for (Link = Readers->Flink; Link != Readers; Link = Link->Flink)
            ReaderCount++;
    }
    return ReaderCount;
}

static
NTSTATUS
W32kRawRegisterClass(
    _In_ const GUID *Class,
    _In_ DWORD Type,
    _Out_ PVOID *Entry)
{
    PAGED_CODE();

    return IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,
                                          PNPNOTIFY_DEVICE_INTERFACE_INCLUDE_EXISTING_INTERFACES, (PVOID)Class,
                                          W32kRawDriverObject, W32kRawInterfaceChange, (PVOID)(ULONG_PTR)Type, Entry);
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
        Count = 1;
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
        if (Status > STATUS_WAIT_0 && Status < STATUS_WAIT_0 + Count)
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
    W32kLeaveUser();
    if (NT_SUCCESS(Status))
        Status = W32kRawRegisterClass(&GUID_DEVINTERFACE_KEYBOARD, RIM_TYPEKEYBOARD, &KeyboardEntry);
    if (NT_SUCCESS(Status))
        Status = W32kRawRegisterClass(&GUID_DEVINTERFACE_MOUSE, RIM_TYPEMOUSE, &MouseEntry);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32kfull: no raw input devices: 0x%08lx\n", Status);
        if (KeyboardEntry != NULL)
            IoUnregisterPlugPlayNotification(KeyboardEntry);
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
    PWSTR Name = NULL;
    UINT Capacity = 0;
    UINT Needed;
    UINT Bytes;

    PAGED_CODE();

    W32kEnterUserShared();
    Device = W32kValidateUserHandle(Handle, W32kUserRawDevice);
    if (Device != NULL)
    {
        Info = Device->Info;
        Name = ExAllocatePoolZero(PagedPool, Device->Name.Length + sizeof(WCHAR), W32K_TAG_RAW_DEVICE);
        if (Name != NULL)
            RtlCopyMemory(Name, Device->Name.Buffer, Device->Name.Length);
        Needed = Device->Name.Length / sizeof(WCHAR) + 1;
    }
    W32kLeaveUser();

    if (Device == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return (UINT)-1;
    }
    if (Command != RIDI_DEVICENAME && Command != RIDI_DEVICEINFO && Command != RIDI_PREPARSEDDATA)
        Status = STATUS_INVALID_PARAMETER;
    else if (Name == NULL)
        Status = STATUS_NO_MEMORY;
    else if (Size == NULL)
        Status = STATUS_ACCESS_VIOLATION;
    if (!NT_SUCCESS(Status))
    {
        if (Name != NULL)
            ExFreePoolWithTag(Name, W32K_TAG_RAW_DEVICE);
        W32kSetLastError((Status == STATUS_INVALID_PARAMETER) ? ERROR_INVALID_PARAMETER :
                         (Status == STATUS_NO_MEMORY) ? ERROR_NOT_ENOUGH_MEMORY : ERROR_NOACCESS);
        return (UINT)-1;
    }

    if (Command == RIDI_DEVICEINFO)
        Needed = sizeof(RID_DEVICE_INFO);
    else if (Command == RIDI_PREPARSEDDATA)
        /* TODO: the preparsed data of HID devices */
        Needed = 0;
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
