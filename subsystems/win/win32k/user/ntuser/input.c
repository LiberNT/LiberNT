/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS Win32k subsystem
 * PURPOSE:          General input functions
 * FILE:             win32ss/user/ntuser/input.c
 * PROGRAMERS:       Casper S. Hornstrup (chorns@users.sourceforge.net)
 *                   Rafal Harabien (rafalh@reactos.org)
 */

#include <win32k.h>
#include <libernt/drivers/kdassist.h>
DBG_DEFAULT_CHANNEL(UserInput);

/* LastRITEventTickCount update cycle has been adjusted from 60s to 1s since NT6 */
#define LAST_RIT_EVENT_UPDATE_INTERVAL 1000UL

#define MOUSE_INPUT_BUFFER_SIZE 64

/* GLOBALS *******************************************************************/

PTHREADINFO ptiRawInput;
PKTIMER MasterTimer = NULL;
PATTACHINFO gpai = NULL;
INT paiCount = 0;

static DWORD LastInputTick = 0;
static DWORD ScreenSaverRequestTick = 0;
static BOOL ScreenSaverRequested = FALSE;

/* FUNCTIONS *****************************************************************/

/*
 * IntLastInputTick
 *
 * Updates or gets last input tick count
 */
static DWORD FASTCALL
IntLastInputTick(BOOL bUpdate)
{
    if (bUpdate)
    {
        LastInputTick = EngGetTickCount32();
        if (gbConsoleSession)
            PoSetSystemState(ES_USER_PRESENT);
        if (gpsi)
        {
            gpsi->dwLastRITEventTickCount = LastInputTick;
            if (gpsi->dwLastRITEventTickCount - gpsi->dwLastSystemRITEventTickCountUpdate >
                LAST_RIT_EVENT_UPDATE_INTERVAL)
            {
                MmWriteableSharedUserData->LastSystemRITEventTickCount = LastInputTick;
                gpsi->dwLastSystemRITEventTickCountUpdate = LastInputTick;
            }
        }
    }
    return LastInputTick;
}

/*
 * DoTheScreenSaver
 *
 * Check if screensaver should be started and sends message to SAS window
 */
VOID FASTCALL
DoTheScreenSaver(VOID)
{
    DWORD Test, TO;

    if (gspv.iScrSaverTimeout > 0 && gspv.bScrSaverActive) // Zero means Off.
    {
        Test = EngGetTickCount32();
        Test = Test - LastInputTick;
        TO = 1000 * gspv.iScrSaverTimeout;
        if (Test > TO)
        {
            TRACE("Screensaver Message Start! Tick %lu Timeout %d \n", Test, gspv.iScrSaverTimeout);

            if (ppiScrnSaver) // We are or we are not the screensaver, prevent reentry...
            {
                if (!(ppiScrnSaver->W32PF_flags & W32PF_IDLESCREENSAVER))
                {
                    ppiScrnSaver->W32PF_flags |= W32PF_IDLESCREENSAVER;
                    ERR("Screensaver is Idle\n");
                }
            }
            else if (!ScreenSaverRequested || ScreenSaverRequestTick != LastInputTick)
            {
                PUSER_MESSAGE_QUEUE ForegroundQueue = IntGetFocusMessageQueue();
                ScreenSaverRequested = TRUE;
                ScreenSaverRequestTick = LastInputTick;
                if (ForegroundQueue && ForegroundQueue->spwndActive)
                    UserPostMessage(hwndSAS, WM_LOGONNOTIFY, LN_START_SCREENSAVE, 1); // lParam 1 == Secure
                else
                    UserPostMessage(hwndSAS, WM_LOGONNOTIFY, LN_START_SCREENSAVE, 0);
            }
        }
    }
}

static const GUID InputKeyboardInterface =
    { 0x884b96c3, 0x56ef, 0x11d1, { 0xbc, 0x8c, 0x00, 0xa0, 0xc9, 0x14, 0x05, 0xdd } };
static const GUID InputMouseInterface =
    { 0x378de44c, 0x56ef, 0x11d1, { 0xbc, 0x8c, 0x00, 0xa0, 0xc9, 0x14, 0x05, 0xdd } };
static const GUID InputInterfaceArrival =
    { 0xCB3A4004, 0x46F0, 0x11D0, { 0xB0, 0x8F, 0x00, 0x60, 0x97, 0x13, 0x05, 0x3F } };
static const GUID InputTargetQueryRemove =
    { 0xCB3A4006, 0x46F0, 0x11D0, { 0xB0, 0x8F, 0x00, 0x60, 0x97, 0x13, 0x05, 0x3F } };
static const GUID InputTargetRemoveCancelled =
    { 0xCB3A4007, 0x46F0, 0x11D0, { 0xB0, 0x8F, 0x00, 0x60, 0x97, 0x13, 0x05, 0x3F } };
static const GUID InputTargetRemoveComplete =
    { 0xCB3A4008, 0x46F0, 0x11D0, { 0xB0, 0x8F, 0x00, 0x60, 0x97, 0x13, 0x05, 0x3F } };

#define INPUT_MAX_DEVICES 16

/* A registration for target device change on an open input device; queued requests and the registration hold it */
typedef struct _INPUT_TARGET
{
    LIST_ENTRY ListEntry;
    struct _INPUT_DEVICE_STATE *State;
    struct _INPUT_DEVICE *Device;
    PVOID Notification;
    volatile LONG References;
    BOOLEAN Retired;
    BOOLEAN Keyboard;
    UNICODE_STRING Path;
} INPUT_TARGET, *PINPUT_TARGET;

typedef enum _INPUT_REQUEST_KIND
{
    InputRequestReopen,
    InputRequestForget
} INPUT_REQUEST_KIND;

typedef struct _INPUT_REQUEST
{
    LIST_ENTRY ListEntry;
    INPUT_REQUEST_KIND Kind;
    PINPUT_TARGET Target;
} INPUT_REQUEST, *PINPUT_REQUEST;

typedef struct _INPUT_DEVICE
{
    HANDLE Handle;
    HANDLE EventHandle;
    PKEVENT ReadEvent;
    IO_STATUS_BLOCK Iosb;
    BOOLEAN Keyboard;
    BOOLEAN ReadPending;
    BOOLEAN ReadDone;
    PINPUT_TARGET Target;
    UNICODE_STRING Path;
    union
    {
        KEYBOARD_INPUT_DATA Keyboard;
        MOUSE_INPUT_DATA Mouse[MOUSE_INPUT_BUFFER_SIZE];
    } Data;
} INPUT_DEVICE, *PINPUT_DEVICE;

typedef struct _INPUT_ARRIVAL
{
    LIST_ENTRY ListEntry;
    BOOLEAN Keyboard;
    UNICODE_STRING Path;
} INPUT_ARRIVAL, *PINPUT_ARRIVAL;

typedef struct _INPUT_DEVICE_STATE
{
    KEVENT ArrivalEvent;
    FAST_MUTEX ArrivalLock;
    LIST_ENTRY Arrivals;
    LIST_ENTRY Requests;
    /* Guards the device handles and their links to the targets; never held while waiting for the USER lock */
    KMUTEX DeviceLock;
    LIST_ENTRY Targets;
    PVOID KeyboardNotification;
    PVOID MouseNotification;
    PINPUT_DEVICE Devices[INPUT_MAX_DEVICES];
} INPUT_DEVICE_STATE, *PINPUT_DEVICE_STATE;

static PDRIVER_OBJECT gInputDriverObject;
static PINPUT_DEVICE_STATE gInputDevices;
static BOOL gKeyboardConnected;

static
VOID
InputDeviceLock(
    _In_ PINPUT_DEVICE_STATE State)
{
    KeWaitForSingleObject(&State->DeviceLock, Executive, KernelMode, FALSE, NULL);
}

static
VOID
InputDeviceUnlock(
    _In_ PINPUT_DEVICE_STATE State)
{
    KeReleaseMutex(&State->DeviceLock, FALSE);
}

static
NTSTATUS
NTAPI
InputQueueArrival(
    _In_ PINPUT_DEVICE_STATE State,
    _In_ PCUNICODE_STRING Path,
    _In_ BOOLEAN Keyboard)
{
    PINPUT_ARRIVAL Arrival;

    Arrival = ExAllocatePoolWithTag(PagedPool, sizeof(*Arrival) + Path->Length, USERTAG_DEVICEINFO);
    if (!Arrival)
        return STATUS_INSUFFICIENT_RESOURCES;

    Arrival->Keyboard = Keyboard;
    Arrival->Path.Buffer = (PWCH)(Arrival + 1);
    Arrival->Path.Length = Path->Length;
    Arrival->Path.MaximumLength = Path->Length;
    RtlCopyMemory(Arrival->Path.Buffer, Path->Buffer, Path->Length);

    ExAcquireFastMutex(&State->ArrivalLock);
    InsertTailList(&State->Arrivals, &Arrival->ListEntry);
    ExReleaseFastMutex(&State->ArrivalLock);
    KeSetEvent(&State->ArrivalEvent, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
InputInterfaceNotification(
    _In_ PVOID NotificationStructure,
    _Inout_opt_ PVOID Context)
{
    PDEVICE_INTERFACE_CHANGE_NOTIFICATION Notification = NotificationStructure;

    if (Context && IsEqualGUID(&Notification->Event, &InputInterfaceArrival))
    {
        InputQueueArrival(Context, Notification->SymbolicLinkName,
                          IsEqualGUID(&Notification->InterfaceClassGuid, &InputKeyboardInterface));
    }
    return STATUS_SUCCESS;
}

static
VOID
InputDevicesStart(VOID)
{
    static const UNICODE_STRING LegacyKeyboard = RTL_CONSTANT_STRING(L"\\Device\\KeyboardClass0");
    static const UNICODE_STRING LegacyMouse = RTL_CONSTANT_STRING(L"\\Device\\PointerClass0");
    PINPUT_DEVICE_STATE State;
    NTSTATUS Status;

    State = ExAllocatePoolZero(NonPagedPool, sizeof(*State), USERTAG_DEVICEINFO);
    if (!State)
        return;

    KeInitializeEvent(&State->ArrivalEvent, SynchronizationEvent, FALSE);
    ExInitializeFastMutex(&State->ArrivalLock);
    InitializeListHead(&State->Arrivals);
    InitializeListHead(&State->Requests);
    KeInitializeMutex(&State->DeviceLock, 0);
    InitializeListHead(&State->Targets);
    gInputDevices = State;

    Status = IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,
                                            PNPNOTIFY_DEVICE_INTERFACE_INCLUDE_EXISTING_INTERFACES,
                                            (PVOID)&InputKeyboardInterface,
                                            gInputDriverObject,
                                            InputInterfaceNotification,
                                            State,
                                            &State->KeyboardNotification);
    if (!NT_SUCCESS(Status))
    {
        ERR("Keyboard interface notification not registered: 0x%08lx\n", Status);
        State->KeyboardNotification = NULL;
        InputQueueArrival(State, &LegacyKeyboard, TRUE);
    }

    Status = IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,
                                            PNPNOTIFY_DEVICE_INTERFACE_INCLUDE_EXISTING_INTERFACES,
                                            (PVOID)&InputMouseInterface,
                                            gInputDriverObject,
                                            InputInterfaceNotification,
                                            State,
                                            &State->MouseNotification);
    if (!NT_SUCCESS(Status))
    {
        ERR("Mouse interface notification not registered: 0x%08lx\n", Status);
        State->MouseNotification = NULL;
        InputQueueArrival(State, &LegacyMouse, FALSE);
    }
}

static
VOID
InputDeviceClose(
    _In_ PINPUT_DEVICE_STATE State,
    _In_ ULONG Index)
{
    PINPUT_DEVICE Device = State->Devices[Index];
    IO_STATUS_BLOCK Iosb;
    HANDLE Handle;

    UserEnterExclusive();
    State->Devices[Index] = NULL;
    UserLeave();

    InputDeviceLock(State);
    if (Device->Target)
    {
        ASSERT(Device->Target->Device == Device);
        Device->Target->Device = NULL;
        Device->Target = NULL;
    }
    Handle = Device->Handle;
    Device->Handle = NULL;
    InputDeviceUnlock(State);

    if (Handle)
    {
        if (Device->ReadPending)
            (void)ZwCancelIoFile(Handle, &Iosb);
        ObCloseHandle(Handle, KernelMode);
    }
    if (Device->ReadPending)
        KeWaitForSingleObject(Device->ReadEvent, Executive, KernelMode, FALSE, NULL);
    ObDereferenceObject(Device->ReadEvent);
    ObCloseHandle(Device->EventHandle, KernelMode);
    ExFreePoolWithTag(Device, USERTAG_DEVICEINFO);
}

static
VOID
InputTargetRelease(
    _In_ PINPUT_TARGET Target)
{
    if (InterlockedDecrement(&Target->References) != 0)
        return;

    ASSERT(Target->Retired);
    ASSERT(Target->Device == NULL);
    ExFreePoolWithTag(Target, USERTAG_DEVICEINFO);
}

static
VOID
InputQueueRequest(
    _In_ PINPUT_DEVICE_STATE State,
    _In_ INPUT_REQUEST_KIND Kind,
    _In_ PINPUT_TARGET Target)
{
    PINPUT_REQUEST Request;

    Request = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Request), USERTAG_DEVICEINFO);
    if (!Request)
    {
        ERR("Input device %wZ stays closed: no memory to hand its removal over\n", &Target->Path);
        return;
    }

    InterlockedIncrement(&Target->References);
    Request->Kind = Kind;
    Request->Target = Target;

    ExAcquireFastMutex(&State->ArrivalLock);
    InsertTailList(&State->Requests, &Request->ListEntry);
    ExReleaseFastMutex(&State->ArrivalLock);
    KeSetEvent(&State->ArrivalEvent, IO_NO_INCREMENT, FALSE);
}

/* The device is closed before its removal goes on, reopened if the removal is cancelled and forgotten once it is
 * gone (handling-a-guid-target-device-*-event). The handle closes here, without the raw input thread: that thread
 * may be waiting for the USER lock, whose holder may be waiting for this removal. */
static
NTSTATUS
NTAPI
InputTargetNotification(
    _In_ PVOID NotificationStructure,
    _Inout_opt_ PVOID Context)
{
    PTARGET_DEVICE_REMOVAL_NOTIFICATION Notification = NotificationStructure;
    PINPUT_TARGET Target = Context;
    HANDLE Handle = NULL;

    if (!Target)
        return STATUS_SUCCESS;

    if (IsEqualGUID(&Notification->Event, &InputTargetQueryRemove))
    {
        InputDeviceLock(Target->State);
        if (Target->Device)
        {
            Handle = Target->Device->Handle;
            Target->Device->Handle = NULL;
        }
        InputDeviceUnlock(Target->State);
        if (Handle)
            ObCloseHandle(Handle, KernelMode);
    }
    else if (IsEqualGUID(&Notification->Event, &InputTargetRemoveCancelled))
    {
        InputQueueRequest(Target->State, InputRequestReopen, Target);
    }
    else if (IsEqualGUID(&Notification->Event, &InputTargetRemoveComplete))
    {
        InputQueueRequest(Target->State, InputRequestForget, Target);
    }

    return STATUS_SUCCESS;
}

static
VOID
InputTargetRegister(
    _In_ PINPUT_DEVICE_STATE State,
    _In_ PINPUT_DEVICE Device)
{
    PFILE_OBJECT FileObject;
    PINPUT_TARGET Target;
    NTSTATUS Status;

    Target = ExAllocatePoolZero(NonPagedPool, sizeof(*Target) + Device->Path.Length, USERTAG_DEVICEINFO);
    if (!Target)
        return;

    Target->State = State;
    Target->Keyboard = Device->Keyboard;
    Target->References = 1;
    Target->Path.Buffer = (PWCH)(Target + 1);
    Target->Path.Length = Device->Path.Length;
    Target->Path.MaximumLength = Device->Path.Length;
    RtlCopyMemory(Target->Path.Buffer, Device->Path.Buffer, Device->Path.Length);

    Status = ObReferenceObjectByHandle(Device->Handle, 0, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL);
    if (NT_SUCCESS(Status))
    {
        InputDeviceLock(State);
        Target->Device = Device;
        Device->Target = Target;
        InputDeviceUnlock(State);

        Status = IoRegisterPlugPlayNotification(EventCategoryTargetDeviceChange,
                                                0,
                                                FileObject,
                                                gInputDriverObject,
                                                InputTargetNotification,
                                                Target,
                                                &Target->Notification);
        ObDereferenceObject(FileObject);
    }
    if (!NT_SUCCESS(Status))
    {
        WARN("Input device %wZ cannot follow its removal: 0x%08lx\n", &Device->Path, Status);
        InputDeviceLock(State);
        Target->Device = NULL;
        Device->Target = NULL;
        InputDeviceUnlock(State);
        ExFreePoolWithTag(Target, USERTAG_DEVICEINFO);
        return;
    }

    InsertTailList(&State->Targets, &Target->ListEntry);
}

/* The device of a registration that ends is closed first; the registration goes once no notification of it runs */
static
VOID
InputTargetRetire(
    _In_ PINPUT_DEVICE_STATE State,
    _In_ PINPUT_TARGET Target)
{
    PINPUT_DEVICE Device;
    ULONG Index;

    if (Target->Retired)
        return;
    Target->Retired = TRUE;

    InputDeviceLock(State);
    Device = Target->Device;
    InputDeviceUnlock(State);

    for (Index = 0; Device && Index < INPUT_MAX_DEVICES; Index++)
    {
        if (State->Devices[Index] == Device)
        {
            InputDeviceClose(State, Index);
            break;
        }
    }
    ASSERT(Target->Device == NULL);

    IoUnregisterPlugPlayNotificationEx(Target->Notification);
    RemoveEntryList(&Target->ListEntry);
    InputTargetRelease(Target);
}

static
VOID
InputDevicesProcessRequests(
    _In_ PINPUT_DEVICE_STATE State,
    _In_ BOOLEAN Stopping)
{
    PINPUT_REQUEST Request;
    PINPUT_TARGET Target;
    PLIST_ENTRY Entry;

    for (;;)
    {
        ExAcquireFastMutex(&State->ArrivalLock);
        Entry = IsListEmpty(&State->Requests) ? NULL : RemoveHeadList(&State->Requests);
        ExReleaseFastMutex(&State->ArrivalLock);
        if (!Entry)
            break;

        Request = CONTAINING_RECORD(Entry, INPUT_REQUEST, ListEntry);
        Target = Request->Target;

        if (!Target->Retired)
        {
            InputTargetRetire(State, Target);
            if (Request->Kind == InputRequestReopen && !Stopping)
                InputQueueArrival(State, &Target->Path, Target->Keyboard);
        }

        InputTargetRelease(Target);
        ExFreePoolWithTag(Request, USERTAG_DEVICEINFO);
    }
}

static
VOID
InputDevicesStop(VOID)
{
    PINPUT_DEVICE_STATE State = gInputDevices;
    PLIST_ENTRY Entry;
    ULONG Index;

    if (!State)
        return;

    if (State->KeyboardNotification)
        IoUnregisterPlugPlayNotificationEx(State->KeyboardNotification);
    if (State->MouseNotification)
        IoUnregisterPlugPlayNotificationEx(State->MouseNotification);

    /* Every registration ends before the state goes: a removal reported meanwhile would queue into it */
    while (!IsListEmpty(&State->Targets))
        InputTargetRetire(State, CONTAINING_RECORD(State->Targets.Flink, INPUT_TARGET, ListEntry));
    InputDevicesProcessRequests(State, TRUE);

    for (Index = 0; Index < INPUT_MAX_DEVICES; Index++)
    {
        if (State->Devices[Index])
            InputDeviceClose(State, Index);
    }

    while (!IsListEmpty(&State->Arrivals))
    {
        Entry = RemoveHeadList(&State->Arrivals);
        ExFreePoolWithTag(CONTAINING_RECORD(Entry, INPUT_ARRIVAL, ListEntry), USERTAG_DEVICEINFO);
    }

    gInputDevices = NULL;
    ExFreePoolWithTag(State, USERTAG_DEVICEINFO);
}

static
NTSTATUS
InputDeviceOpenSynchronous(
    _In_ PINPUT_DEVICE Device,
    _Out_ PHANDLE Handle)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK Block;

    InitializeObjectAttributes(&ObjectAttributes, &Device->Path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    return ZwOpenFile(Handle, SYNCHRONIZE | FILE_READ_DATA, &ObjectAttributes, &Block,
                      FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
}

static
NTSTATUS
InputDeviceControl(
    _In_ PINPUT_DEVICE Device,
    _In_ ULONG IoControlCode,
    _In_reads_bytes_(InputLength) PVOID Input,
    _In_ ULONG InputLength)
{
    IO_STATUS_BLOCK Block;
    HANDLE Handle;
    NTSTATUS Status;

    Status = InputDeviceOpenSynchronous(Device, &Handle);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ZwDeviceIoControlFile(Handle, NULL, NULL, NULL, &Block, IoControlCode, Input, InputLength, NULL, 0);
    ZwClose(Handle);
    return Status;
}

/* Callers hold the USER lock or run on the raw input thread, which owns the device table. */
BOOL
NTAPI
UserKeyboardPresent(VOID)
{
    PINPUT_DEVICE_STATE State = gInputDevices;
    ULONG Index;

    for (Index = 0; State && Index < INPUT_MAX_DEVICES; Index++)
    {
        if (State->Devices[Index] && State->Devices[Index]->Keyboard)
            return TRUE;
    }
    return FALSE;
}

VOID
NTAPI
UserSendKeyboardControl(
    _In_ ULONG IoControlCode,
    _In_reads_bytes_(InputLength) PVOID Input,
    _In_ ULONG InputLength)
{
    PINPUT_DEVICE_STATE State = gInputDevices;
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; State && Index < INPUT_MAX_DEVICES; Index++)
    {
        if (!State->Devices[Index] || !State->Devices[Index]->Keyboard)
            continue;
        Status = InputDeviceControl(State->Devices[Index], IoControlCode, Input, InputLength);
        if (!NT_SUCCESS(Status))
            WARN("Keyboard control 0x%08lx failed on %wZ: 0x%08lx\n", IoControlCode, &State->Devices[Index]->Path, Status);
    }
}

static
VOID
InputKeyboardConnected(
    _In_ PINPUT_DEVICE_STATE State,
    _In_ PINPUT_DEVICE Device)
{
    HANDLE Handle;

    if (gKeyboardConnected)
    {
        UserEnterShared();
        UserRefreshKeyboardIndicators();
        UserLeave();
        UserSetKeyboardTypematic();
        return;
    }

    gKeyboardConnected = TRUE;
    TRACE("Keyboard connected!\n");
    InputDeviceLock(State);
    if (Device->Handle && NT_SUCCESS(InputDeviceOpenSynchronous(Device, &Handle)))
    {
        UserInitKeyboard(Handle);
        ZwClose(Handle);
    }
    InputDeviceUnlock(State);
    UserEnterExclusive();
    UserRegisterHotKey(PWND_BOTTOM, IDHK_WINKEY, MOD_WIN, 0);
    UserRegisterHotKey(PWND_BOTTOM, IDHK_SNAP_LEFT, MOD_WIN, VK_LEFT);
    UserRegisterHotKey(PWND_BOTTOM, IDHK_SNAP_RIGHT, MOD_WIN, VK_RIGHT);
    UserRegisterHotKey(PWND_BOTTOM, IDHK_SNAP_UP, MOD_WIN, VK_UP);
    UserRegisterHotKey(PWND_BOTTOM, IDHK_SNAP_DOWN, MOD_WIN, VK_DOWN);
    UserRegisterHotKey(PWND_BOTTOM, IDHK_LANG_NEXT, MOD_WIN, VK_SPACE);
    UserRegisterHotKey(PWND_BOTTOM, IDHK_LANG_PREV, MOD_WIN | MOD_SHIFT, VK_SPACE);
    SetDebugHotKeys();
    UserLeave();
}

static
VOID
InputDeviceAttach(
    _In_ PINPUT_DEVICE_STATE State,
    _In_ PINPUT_ARRIVAL Arrival)
{
    OBJECT_ATTRIBUTES ObjectAttributes, EventAttributes;
    IO_STATUS_BLOCK Iosb;
    PINPUT_DEVICE Device;
    HANDLE Handle;
    ULONG Index, Free = INPUT_MAX_DEVICES;
    NTSTATUS Status;

    for (Index = 0; Index < INPUT_MAX_DEVICES; Index++)
    {
        if (!State->Devices[Index])
        {
            if (Free == INPUT_MAX_DEVICES)
                Free = Index;
        }
        else if (RtlEqualUnicodeString(&State->Devices[Index]->Path, &Arrival->Path, TRUE))
        {
            return;
        }
    }
    if (Free == INPUT_MAX_DEVICES)
    {
        ERR("No room for input device %wZ\n", &Arrival->Path);
        return;
    }

    Device = ExAllocatePoolZero(NonPagedPool, sizeof(*Device) + Arrival->Path.Length, USERTAG_DEVICEINFO);
    if (!Device)
        return;
    Device->Keyboard = Arrival->Keyboard;
    Device->Path.Buffer = (PWCH)(Device + 1);
    Device->Path.Length = Arrival->Path.Length;
    Device->Path.MaximumLength = Arrival->Path.Length;
    RtlCopyMemory(Device->Path.Buffer, Arrival->Path.Buffer, Arrival->Path.Length);

    InitializeObjectAttributes(&ObjectAttributes, &Device->Path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwOpenFile(&Device->Handle, FILE_ALL_ACCESS, &ObjectAttributes, &Iosb, FILE_SHARE_READ | FILE_SHARE_WRITE, 0);
    if (NT_SUCCESS(Status))
    {
        /* Reads complete on an event of the device's own: a removal closes the file without the raw input thread */
        InitializeObjectAttributes(&EventAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
        Status = ZwCreateEvent(&Device->EventHandle, EVENT_ALL_ACCESS, &EventAttributes, NotificationEvent, FALSE);
        if (NT_SUCCESS(Status))
        {
            Status = ObReferenceObjectByHandle(Device->EventHandle, EVENT_ALL_ACCESS, *ExEventObjectType, KernelMode,
                                               (PVOID *)&Device->ReadEvent, NULL);
            if (!NT_SUCCESS(Status))
                ObCloseHandle(Device->EventHandle, KernelMode);
        }
        if (!NT_SUCCESS(Status))
            ObCloseHandle(Device->Handle, KernelMode);
    }
    if (!NT_SUCCESS(Status))
    {
        WARN("Opening input device %wZ failed: 0x%08lx\n", &Arrival->Path, Status);
        ExFreePoolWithTag(Device, USERTAG_DEVICEINFO);
        return;
    }

    InputTargetRegister(State, Device);

    UserEnterExclusive();
    State->Devices[Free] = Device;
    UserLeave();

    if (Device->Keyboard)
    {
        InputKeyboardConnected(State, Device);
    }
    else
    {
        InputDeviceLock(State);
        if (Device->Handle && NT_SUCCESS(InputDeviceOpenSynchronous(Device, &Handle)))
        {
            RawInputSetMouseAttributes(Handle);
            ZwClose(Handle);
        }
        InputDeviceUnlock(State);
    }
    RawInputUpdateDevices();
}

static
VOID
InputDevicesAttachArrivals(
    _In_ PINPUT_DEVICE_STATE State)
{
    PLIST_ENTRY Entry;

    InputDevicesProcessRequests(State, FALSE);

    for (;;)
    {
        ExAcquireFastMutex(&State->ArrivalLock);
        Entry = IsListEmpty(&State->Arrivals) ? NULL : RemoveHeadList(&State->Arrivals);
        ExReleaseFastMutex(&State->ArrivalLock);
        if (!Entry)
            break;
        InputDeviceAttach(State, CONTAINING_RECORD(Entry, INPUT_ARRIVAL, ListEntry));
        ExFreePoolWithTag(CONTAINING_RECORD(Entry, INPUT_ARRIVAL, ListEntry), USERTAG_DEVICEINFO);
    }
}

static
ULONG
InputDevicesPrepareWait(
    _Inout_ PVOID *WaitObjects,
    _Inout_ PULONG WaitCount)
{
    PINPUT_DEVICE_STATE State = gInputDevices;
    LARGE_INTEGER ByteOffset;
    PINPUT_DEVICE Device;
    ULONG Index, Expected = 0;
    NTSTATUS Status;

    if (!State)
        return 0;

    InputDevicesAttachArrivals(State);
    WaitObjects[(*WaitCount)++] = &State->ArrivalEvent;
    Expected++;

    ByteOffset.QuadPart = 0;
    for (Index = 0; Index < INPUT_MAX_DEVICES; Index++)
    {
        Device = State->Devices[Index];
        if (!Device)
            continue;
        Expected++;
        if (!Device->ReadPending && !Device->ReadDone)
        {
            InputDeviceLock(State);
            Status = STATUS_FILE_CLOSED;
            if (Device->Handle)
            {
                Status = ZwReadFile(Device->Handle,
                                    Device->EventHandle,
                                    NULL,
                                    NULL,
                                    &Device->Iosb,
                                    &Device->Data,
                                    Device->Keyboard ? sizeof(KEYBOARD_INPUT_DATA) : sizeof(Device->Data.Mouse),
                                    &ByteOffset,
                                    NULL);
            }
            InputDeviceUnlock(State);
            if (Status == STATUS_PENDING)
            {
                Device->ReadPending = TRUE;
            }
            else
            {
                Device->Iosb.Status = Status;
                Device->ReadDone = TRUE;
            }
        }
        if (Device->ReadPending)
            WaitObjects[(*WaitCount)++] = Device->ReadEvent;
    }
    return Expected;
}

static
BOOLEAN
InputDevicesSignaled(
    _In_ PVOID Object)
{
    PINPUT_DEVICE_STATE State = gInputDevices;
    PINPUT_DEVICE Device;
    ULONG Index;

    if (!State)
        return FALSE;
    if (Object == &State->ArrivalEvent)
        return TRUE;

    for (Index = 0; Index < INPUT_MAX_DEVICES; Index++)
    {
        Device = State->Devices[Index];
        if (Device && Device->ReadPending && Object == Device->ReadEvent)
        {
            Device->ReadPending = FALSE;
            Device->ReadDone = TRUE;
            return TRUE;
        }
    }
    return FALSE;
}

static
VOID
InputProcessMouse(
    _In_ PINPUT_DEVICE Device)
{
    ULONG MouseInputCount, i;
    BOOL MouseInputProcessed = FALSE;

    if ((Device->Iosb.Information > sizeof(Device->Data.Mouse)) || (Device->Iosb.Information % sizeof(MOUSE_INPUT_DATA)))
    {
        ERR("Mouse returned an invalid byte count: %Iu.\n", Device->Iosb.Information);
        return;
    }

    MouseInputCount = (ULONG)(Device->Iosb.Information / sizeof(MOUSE_INPUT_DATA));
    for (i = 0; i < MouseInputCount; ++i)
    {
        PMOUSE_INPUT_DATA MouseInput = &Device->Data.Mouse[i];

        if (!MouseInput->Flags &&
            !MouseInput->ButtonFlags &&
            !MouseInput->ButtonData &&
            !MouseInput->LastX &&
            !MouseInput->LastY)
            continue;

        if (!MouseInputProcessed)
        {
            IntLastInputTick(TRUE);
            UserEnterExclusive();
            RawInputSetSourceDevice(&Device->Path);
            MouseInputProcessed = TRUE;
        }

        UserProcessMouseInput(MouseInput);
    }

    if (MouseInputProcessed)
    {
        RawInputSetSourceDevice(NULL);
        UserLeave();
    }
}

static
VOID
InputDevicesProcess(VOID)
{
    PINPUT_DEVICE_STATE State = gInputDevices;
    PINPUT_DEVICE Device;
    ULONG Index;

    for (Index = 0; State && Index < INPUT_MAX_DEVICES; Index++)
    {
        Device = State->Devices[Index];
        if (!Device || !Device->ReadDone)
            continue;
        Device->ReadDone = FALSE;

        if (!NT_SUCCESS(Device->Iosb.Status))
        {
            WARN("Input device %wZ stopped: 0x%08lx\n", &Device->Path, Device->Iosb.Status);
            InputDeviceClose(State, Index);
            continue;
        }

        if (!Device->Keyboard)
        {
            TRACE("MouseEvent\n");
            InputProcessMouse(Device);
            continue;
        }

        TRACE("KeyboardEvent: %s %04x\n",
              (Device->Data.Keyboard.Flags & KEY_BREAK) ? "up" : "down",
              Device->Data.Keyboard.MakeCode);

        IntLastInputTick(TRUE);

        UserEnterExclusive();
        RawInputSetSourceDevice(&Device->Path);
        UserProcessKeyboardInput(&Device->Data.Keyboard);
        RawInputSetSourceDevice(NULL);
        UserLeave();
    }
}

typedef struct _CONSOLE_INPUT_CHANGE
{
    KEVENT Request;
    KEVENT Done;
} CONSOLE_INPUT_CHANGE, *PCONSOLE_INPUT_CHANGE;

static PCONSOLE_INPUT_CHANGE gConsoleInputChange;
static BOOLEAN gbConsoleInputStarted;

/* Only the raw input thread opens and closes the physical input devices */
static
VOID
ConsoleInputApply(VOID)
{
    if (gbConsoleSession && !gbConsoleInputStarted)
    {
        HidInputStart();
        TouchInputStart();
        InputDevicesStart();
        gbConsoleInputStarted = TRUE;
    }
    else if (!gbConsoleSession && gbConsoleInputStarted)
    {
        InputDevicesStop();
        HidInputStop();
        TouchInputStop();
        gbConsoleInputStarted = FALSE;
    }
    KeSetEvent(&gConsoleInputChange->Done, IO_NO_INCREMENT, FALSE);
}

BOOLEAN
NTAPI
UserChangeConsoleInput(VOID)
{
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(ptiRawInput != NULL);

    Timeout.QuadPart = -10 * 1000 * 10000LL;
    KeClearEvent(&gConsoleInputChange->Done);
    KeSetEvent(&gConsoleInputChange->Request, IO_NO_INCREMENT, FALSE);
    UserLeave();
    Status = KeWaitForSingleObject(&gConsoleInputChange->Done, UserRequest, KernelMode, FALSE, &Timeout);
    UserEnterExclusive();
    if (Status != STATUS_SUCCESS)
        ERR("The raw input thread did not follow the console: 0x%08lx\n", Status);
    return Status == STATUS_SUCCESS;
}

/* The network debugger gets its key once it has a network, often after the desktop was painted */
static PKEVENT
AssistKeyOpen(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(KD_ASSIST_KEY_EVENT);
    HANDLE Handle;
    PKEVENT Event;

    /* The handle stays open, so the event lives as long as the system */
    Event = IoCreateSynchronizationEvent(&Name, &Handle);
    if (Event)
        KeClearEvent(Event);

    return Event;
}

/* A session that does not own the display and input still runs its own timers */
static VOID
RawInputThreadTimers(VOID)
{
    PVOID WaitObjects[2];
    KWAIT_BLOCK WaitBlockArray[RTL_NUMBER_OF(WaitObjects)];
    PVOID ShutdownEvent;
    NTSTATUS Status;

    ASSERT(MasterTimer != NULL);

    UserEnterExclusive();
    StartTheTimers();
    UserLeave();

    PoRequestShutdownEvent(&ShutdownEvent);
    WaitObjects[0] = ShutdownEvent;
    WaitObjects[1] = MasterTimer;
    for (;;)
    {
        Status = KeWaitForMultipleObjects(RTL_NUMBER_OF(WaitObjects),
                                          WaitObjects,
                                          WaitAny,
                                          UserRequest,
                                          KernelMode,
                                          TRUE,
                                          NULL,
                                          WaitBlockArray);
        if (Status == STATUS_WAIT_1)
        {
            UserEnterShared();
            if (!ProcessTimers(FALSE))
            {
                UserLeave();
                UserEnterExclusive();
                ProcessTimers(TRUE);
            }
            UserLeave();
        }
        else if (Status == STATUS_WAIT_0)
        {
            break;
        }
        else if ((Status == STATUS_ALERTED || Status == STATUS_USER_APC) &&
                 PsIsThreadTerminating(PsGetCurrentThread()))
        {
            break;
        }
    }
}

/*
 * RawInputThreadMain
 *
 * Reads data from input devices and supports win32 timers
 */
VOID NTAPI
RawInputThreadMain(VOID)
{
    NTSTATUS Status;
    PVOID WaitObjects[7 + HIDINPUT_MAX_DEVICES + HIDINPUT_MAX_RAW_DEVICES + TOUCHINPUT_MAX_DEVICES + 2 + INPUT_MAX_DEVICES + 2];
    PVOID pSignaledObject = NULL;
    KWAIT_BLOCK WaitBlockArray[RTL_NUMBER_OF(WaitObjects)];
    ULONG cWaitObjects = 0, cExpectedWaitObjects;
    PVOID ShutdownEvent;
    PKEVENT AssistKey;
    HWINSTA hWinSta;
    BOOL SyncDisplay;
    PUSER_SESSION Session;

    ptiRawInput = GetW32ThreadInfo();
    ptiRawInput->TIF_flags |= TIF_SYSTEMTHREAD;
    ptiRawInput->pClientInfo->dwTIFlags = ptiRawInput->TIF_flags;

    TRACE("Raw Input Thread %p\n", ptiRawInput);

    KeSetPriorityThread(&PsGetCurrentThread()->Tcb,
                        LOW_REALTIME_PRIORITY + 3);

    Session = UserGetCurrentSession();
    ASSERT(Session != NULL);
    if (Session != ReadPointerAcquire((PVOID volatile *)&gpDisplaySession))
    {
        RawInputThreadTimers();
        TRACE("Raw Input Thread Exit!\n");
        return;
    }

    Status = ObOpenObjectByPointer(UserGetDisplayInputWindowStation(),
                                   0,
                                   NULL,
                                   MAXIMUM_ALLOWED,
                                   ExWindowStationObjectType,
                                   UserMode,
                                   (PHANDLE)&hWinSta);
    if (NT_SUCCESS(Status))
    {
        UserSetProcessWindowStation(hWinSta);
    }
    else
    {
        ASSERT(FALSE);
        /* Failed to open the interactive winsta! What now? */
    }

    UserEnterExclusive();
    StartTheTimers();
    UserLeave();

    ASSERT(ReadPointerAcquire((PVOID volatile *)&gpDisplaySession) != NULL);
    ConsoleInputApply();

    AssistKey = AssistKeyOpen();
    PoRequestShutdownEvent(&ShutdownEvent);
    for (;;)
    {
        SyncDisplay = FALSE;

        /* Reset WaitHandles array */
        cWaitObjects = 0;
        WaitObjects[cWaitObjects++] = ShutdownEvent;
        WaitObjects[cWaitObjects++] = MasterTimer;
        WaitObjects[cWaitObjects++] = &gConsoleInputChange->Request;
        if (AssistKey)
            WaitObjects[cWaitObjects++] = AssistKey;
        cExpectedWaitObjects = cWaitObjects;
        cExpectedWaitObjects += HidInputPrepareWait(WaitObjects, &cWaitObjects);
        cExpectedWaitObjects += TouchInputPrepareWait(WaitObjects, &cWaitObjects);
        cExpectedWaitObjects += InputDevicesPrepareWait(WaitObjects, &cWaitObjects);

        /* If all objects are pending, wait for them */
        if (cWaitObjects == cExpectedWaitObjects)
        {
            Status = KeWaitForMultipleObjects(cWaitObjects,
                                              WaitObjects,
                                              WaitAny,
                                              UserRequest,
                                              KernelMode,
                                              TRUE,
                                              NULL,
                                              WaitBlockArray);

            if ((Status >= STATUS_WAIT_0) &&
                (Status < (STATUS_WAIT_0 + (LONG)cWaitObjects)))
            {
                /* Some device has finished reading */
                pSignaledObject = WaitObjects[Status - STATUS_WAIT_0];

                if (pSignaledObject == MasterTimer)
                {
                    UserEnterShared();
                    if (!ProcessTimers(FALSE))
                    {
                        UserLeave();
                        UserEnterExclusive();
                        ProcessTimers(TRUE);
                    }
                    UserLeave();
                    SyncDisplay = TRUE;
                }
                else if (pSignaledObject == ShutdownEvent)
                {
                    break;
                }
                else if (pSignaledObject == &gConsoleInputChange->Request)
                {
                    ConsoleInputApply();
                    continue;
                }
                else if (pSignaledObject == AssistKey)
                {
                    UserEnterExclusive();
                    UserRedrawDesktopPicture();
                    UserLeave();
                    continue;
                }
                else if (!InputDevicesSignaled(pSignaledObject) &&
                         !HidInputSignaled(pSignaledObject) &&
                         !TouchInputSignaled(pSignaledObject))
                {
                    ASSERT(FALSE);
                }
            }
            else if ((Status == STATUS_ALERTED || Status == STATUS_USER_APC) &&
                     PsIsThreadTerminating(PsGetCurrentThread()))
            {
                break;
            }
        }

        InputDevicesProcess();

        if (HidInputProcess())
            IntLastInputTick(TRUE);
        if (TouchInputProcess())
            IntLastInputTick(TRUE);

        /* A display-only synchronization can copy a whole frame. Do not
         * hold USER across it or delay input already in this batch. */
        if (SyncDisplay)
            SynchronizeDriver(GCAPS2_SYNCTIMER);
    }

    InputDevicesStop();
    HidInputStop();
    TouchInputStop();
    gbConsoleInputStarted = FALSE;

    TRACE("Raw Input Thread Exit!\n");
}

/*
 * InitInputImpl
 *
 * Inits input implementation
 */
CODE_SEG("INIT")
NTSTATUS
NTAPI
InitInputImpl(
    _In_ PDRIVER_OBJECT DriverObject)
{
    gInputDriverObject = DriverObject;
    MasterTimer = ExAllocatePoolWithTag(NonPagedPool, sizeof(KTIMER), USERTAG_SYSTEM);
    if (!MasterTimer)
    {
        ERR("Failed to allocate memory\n");
        ASSERT(FALSE);
        return STATUS_UNSUCCESSFUL;
    }
    KeInitializeTimer(MasterTimer);
    gConsoleInputChange = ExAllocatePoolWithTag(NonPagedPool, sizeof(*gConsoleInputChange), USERTAG_SYSTEM);
    if (!gConsoleInputChange)
    {
        ExFreePoolWithTag(MasterTimer, USERTAG_SYSTEM);
        MasterTimer = NULL;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    KeInitializeEvent(&gConsoleInputChange->Request, SynchronizationEvent, FALSE);
    KeInitializeEvent(&gConsoleInputChange->Done, NotificationEvent, FALSE);

    return STATUS_SUCCESS;
}

VOID
NTAPI
FreeInputImpl(VOID)
{
    if (MasterTimer)
    {
        KeCancelTimer(MasterTimer);
        ExFreePoolWithTag(MasterTimer, USERTAG_SYSTEM);
        MasterTimer = NULL;
    }
    if (gConsoleInputChange)
    {
        ExFreePoolWithTag(gConsoleInputChange, USERTAG_SYSTEM);
        gConsoleInputChange = NULL;
    }
}

BOOL FASTCALL
IntBlockInput(PTHREADINFO pti, BOOL BlockIt)
{
    PTHREADINFO OldBlock;
    ASSERT(pti);

    if(!pti->rpdesk || ((pti->TIF_flags & TIF_INCLEANUP) && BlockIt))
    {
        /*
         * Fail blocking if exiting the thread
         */

        return FALSE;
    }

    /*
     * FIXME: Check access rights of the window station
     *        e.g. services running in the service window station cannot block input
     */
    if(!ThreadHasInputAccess(pti) ||
       !IntIsActiveDesktop(pti->rpdesk))
    {
        EngSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    ASSERT(pti->rpdesk);
    OldBlock = pti->rpdesk->BlockInputThread;
    if(OldBlock)
    {
        if(OldBlock != pti)
        {
            EngSetLastError(ERROR_ACCESS_DENIED);
            return FALSE;
        }
        pti->rpdesk->BlockInputThread = (BlockIt ? pti : NULL);
        return OldBlock == NULL;
    }

    pti->rpdesk->BlockInputThread = (BlockIt ? pti : NULL);
    return OldBlock == NULL;
}

BOOL
APIENTRY
NtUserBlockInput(
    BOOL BlockIt)
{
    BOOL ret;

    TRACE("Enter NtUserBlockInput\n");
    UserEnterExclusive();

    ret = IntBlockInput(PsGetCurrentThreadWin32Thread(), BlockIt);

    UserLeave();
    TRACE("Leave NtUserBlockInput, ret=%i\n", ret);

    return ret;
}

static NTSTATUS FASTCALL
IntAttachThreadInput(PTHREADINFO ptiFrom, PTHREADINFO ptiTo, BOOL fAttach, BOOL fThreadExit);

BOOL
FASTCALL
IsRemoveAttachThread(PTHREADINFO pti)
{
    NTSTATUS Status;
    PATTACHINFO pai;
    BOOL Ret = TRUE;
    PTHREADINFO ptiFrom = NULL, ptiTo = NULL;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(pti->TIF_flags & TIF_INCLEANUP);

    do
    {
       if (!gpai) return TRUE;

       pai = gpai; // Bottom of the list.

       do
       {
          if (pai->pti2 == pti)
          {
             ptiFrom = pai->pti1;
             ptiTo = pti;
             break;
          }
          if (pai->pti1 == pti)
          {
             ptiFrom = pti;
             ptiTo = pai->pti2;
             break;
          }
          pai = pai->paiNext;

       } while (pai);

       if (!pai) break;

       Status = IntAttachThreadInput(ptiFrom, ptiTo, FALSE, TRUE);
       ASSERT(NT_SUCCESS(Status));
       if (!NT_SUCCESS(Status)) Ret = FALSE;

    } while (Ret);

#if DBG
    for (pai = gpai; pai; pai = pai->paiNext)
        ASSERT(pai->pti1 != pti && pai->pti2 != pti);
#endif

    return Ret;
}

static BOOL
IntIsInThreadGroup(_In_reads_(Count) PTHREADINFO *Group, _In_ ULONG Count, _In_ PTHREADINFO pti)
{
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (Group[i] == pti)
            return TRUE;
    }
    return FALSE;
}

/* Threads linked through the attach list, directly or not, share one queue. */
static ULONG
IntGetThreadGroup(_In_ PTHREADINFO pti, _Out_writes_(MaxCount) PTHREADINFO *Group, _In_ ULONG MaxCount)
{
    PATTACHINFO pai;
    ULONG Count = 1;
    BOOL Grown;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(MaxCount >= 1);
    Group[0] = pti;
    do
    {
        Grown = FALSE;
        for (pai = gpai; pai; pai = pai->paiNext)
        {
            BOOL In1 = IntIsInThreadGroup(Group, Count, pai->pti1);
            BOOL In2 = IntIsInThreadGroup(Group, Count, pai->pti2);

            if (In1 == In2)
                continue;
            ASSERT(Count < MaxCount);
            if (Count >= MaxCount)
                return Count;
            Group[Count++] = In1 ? pai->pti2 : pai->pti1;
            Grown = TRUE;
        }
    } while (Grown);
    return Count;
}

static VOID
IntLeaveSharedQueue(_Inout_ PTHREADINFO pti)
{
    PUSER_MESSAGE_QUEUE MessageQueue = pti->MessageQueue;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(MessageQueue->cThreads >= 1);
    if (MessageQueue->cThreads == 1)
    {
        MsqDestroyMessageQueue(pti);
        return;
    }
    MessageQueue->cThreads--;
    if (MessageQueue->ptiSysLock == pti)
        MessageQueue->ptiSysLock = NULL;
    IntDereferenceMessageQueue(MessageQueue);
}

static VOID
IntJoinQueue(_Inout_ PTHREADINFO pti, _Inout_ PUSER_MESSAGE_QUEUE MessageQueue)
{
    ASSERT(UserIsEnteredExclusive());
    pti->MessageQueue = MessageQueue;
    MessageQueue->cThreads++;
    IntReferenceMessageQueue(MessageQueue);
}

static NTSTATUS FASTCALL
IntAttachThreadInput(PTHREADINFO ptiFrom, PTHREADINFO ptiTo, BOOL fAttach, BOOL fThreadExit)
{
    MSG msg;
    PATTACHINFO pai;
    PCURICON_OBJECT CurIcon;
    PTHREADINFO GroupBuffer[16];
    PTHREADINFO *Group = GroupBuffer;
    ULONG GroupCount, GroupMax, i;
    BOOL Clipped;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(!fThreadExit || !fAttach);
    ASSERT(!fThreadExit || ((ptiFrom->TIF_flags | ptiTo->TIF_flags) & TIF_INCLEANUP));

    /* Can not be the same thread. */
    if (ptiFrom == ptiTo) return STATUS_INVALID_PARAMETER;

    /* Do not attach to system threads or between different desktops. */
    if (!fThreadExit &&
        (ptiFrom->TIF_flags & TIF_DONTATTACHQUEUE ||
         ptiTo->TIF_flags & TIF_DONTATTACHQUEUE ||
         ptiFrom->rpdesk != ptiTo->rpdesk))
        return STATUS_ACCESS_DENIED;

    /* MSDN Note:
       Keyboard and mouse events received by both threads are processed by the thread specified by the idAttachTo.
     */

    if (!fAttach && !gpai) return STATUS_INVALID_PARAMETER;

    GroupMax = 2 * paiCount + 2;
    if (GroupMax > RTL_NUMBER_OF(GroupBuffer))
    {
        Group = ExAllocatePoolWithTag(PagedPool, GroupMax * sizeof(PTHREADINFO), USERTAG_ATTACHINFO);
        if (!Group) return STATUS_NO_MEMORY;
    }
    else
    {
        GroupMax = RTL_NUMBER_OF(GroupBuffer);
    }

    /* If Attach set, allocate and link. */
    if (fAttach)
    {
        GroupCount = IntGetThreadGroup(ptiFrom, Group, GroupMax);
        ASSERT(GroupCount >= 1);

        pai = ExAllocatePoolWithTag(PagedPool, sizeof(ATTACHINFO), USERTAG_ATTACHINFO);
        if (!pai)
        {
            if (Group != GroupBuffer) ExFreePoolWithTag(Group, USERTAG_ATTACHINFO);
            return STATUS_NO_MEMORY;
        }

        pai->paiNext = gpai;
        pai->pti1 = ptiFrom;
        pai->pti2 = ptiTo;
        gpai = pai;
        ASSERT(UserIsEnteredExclusive());
        paiCount++;
        TRACE("Attach Allocated! ptiFrom 0x%p  ptiTo 0x%p paiCount %d\n",ptiFrom,ptiTo,paiCount);

        if (ptiTo->MessageQueue != ptiFrom->MessageQueue)
        {
           PUSER_MESSAGE_QUEUE OldQueue = ptiFrom->MessageQueue;
           PUSER_MESSAGE_QUEUE NewQueue = ptiTo->MessageQueue;

           ASSERT(!IntIsInThreadGroup(Group, GroupCount, ptiTo));
           ASSERT(OldQueue->cThreads == GroupCount);

           if (OldQueue == gpqForeground)
           {
              TRACE("ptiFrom is Foreground\n");
              NewQueue->spwndActive  = OldQueue->spwndActive;
              NewQueue->spwndFocus   = OldQueue->spwndFocus;
              NewQueue->spwndCapture = OldQueue->spwndCapture;
              NewQueue->QF_flags    ^= ((NewQueue->QF_flags ^ OldQueue->QF_flags) & QF_CAPTURELOCKED);
              RtlCopyMemory(&NewQueue->CaretInfo,
                            &OldQueue->CaretInfo,
                            sizeof(NewQueue->CaretInfo));
              Clipped = IntGetSysCursorInfo()->bClipped;
              IntSetFocusMessageQueue(NULL);
              IntSetFocusMessageQueue(NewQueue);
              IntGetSysCursorInfo()->bClipped = Clipped;
              IntSetForegroundThread(ptiTo);
           }
           else
           {
              TRACE("ptiFrom NOT Foreground\n");
              if ( NewQueue->spwndActive == 0 )
                  NewQueue->spwndActive = OldQueue->spwndActive;
              if ( NewQueue->spwndFocus == 0 )
                  NewQueue->spwndFocus  = OldQueue->spwndFocus;
           }

           CurIcon = OldQueue->CursorObject;
           if (CurIcon)
           {
              // Could be global. Keep it above the water line!
              UserReferenceObject(CurIcon);
           }

           if (OldQueue->QF_flags & QF_MOUSEMOVED)
              IntCoalesceMouseMove(ptiFrom);

           for (i = 0; i < GroupCount; i++)
           {
              ASSERT(Group[i]->MessageQueue == OldQueue);
              MsqMoveMouseMessages(OldQueue, NewQueue, Group[i]);
              NewQueue->iCursorLevel -= Group[i]->iCursorLevel;
              IntLeaveSharedQueue(Group[i]);
              IntJoinQueue(Group[i], NewQueue);
           }

           if (CurIcon && UserObjectInDestroy(UserHMGetHandle(CurIcon)))
           {
              UserDereferenceObject(CurIcon);
              CurIcon = NULL;
           }

           // Pass cursor From if To is null. Pass test_SetCursor parent_id == current pti ID.
           if (CurIcon && NewQueue->CursorObject == NULL)
           {
              TRACE("ptiTo receiving ptiFrom Cursor\n");
              NewQueue->CursorObject = CurIcon;
           }
           else if (CurIcon)
           {
              UserDereferenceObject(CurIcon);
           }

           TRACE("ptiTo S Share count %u\n", NewQueue->cThreads);
        }
        else
        {
           TRACE("Attach Threads are already associated!\n");
        }
    }
    else /* If clear, unlink and free it. */
    {
        BOOL Hit = FALSE;
        PATTACHINFO *ppai;

        /* Search list and free if found or return false. */
        ppai = &gpai;
        while (*ppai != NULL)
        {
           if ( (*ppai)->pti2 == ptiTo && (*ppai)->pti1 == ptiFrom )
           {
              pai = *ppai;
              /* Remove it from the list */
              *ppai = (*ppai)->paiNext;
              ExFreePoolWithTag(pai, USERTAG_ATTACHINFO);
              ASSERT(UserIsEnteredExclusive());
              paiCount--;
              Hit = TRUE;
              break;
           }
           ppai = &((*ppai)->paiNext);
        }

        if (!Hit)
        {
           if (Group != GroupBuffer) ExFreePoolWithTag(Group, USERTAG_ATTACHINFO);
           return STATUS_INVALID_PARAMETER;
        }

        TRACE("Attach Free! ptiFrom 0x%p  ptiTo 0x%p paiCount %d\n",ptiFrom,ptiTo,paiCount);

        GroupCount = IntGetThreadGroup(ptiFrom, Group, GroupMax);

        if (ptiTo->MessageQueue != ptiFrom->MessageQueue)
        {
           ERR("Detaching Threads are not associated!\n");
        }
        else if (IntIsInThreadGroup(Group, GroupCount, ptiTo))
        {
           TRACE("Threads stay associated through other attachments\n");
        }
        else
        {
           PUSER_MESSAGE_QUEUE OldQueue = ptiTo->MessageQueue;
           PUSER_MESSAGE_QUEUE NewQueue;
           PWND spwndActive = OldQueue->spwndActive;
           PWND spwndFocus  = OldQueue->spwndFocus;
           PWND spwndCapture = OldQueue->spwndCapture;
           BOOL bForeground = (OldQueue == gpqForeground);

           ASSERT(OldQueue->cThreads > GroupCount);

           if (gptiForeground && IntIsInThreadGroup(Group, GroupCount, gptiForeground))
           {
              TRACE("ptiTo is now pti FG.\n");
              // MessageQueue foreground is set so switch threads.
              IntSetForegroundThread(ptiTo);
           }
           if (OldQueue->ptiMouse && IntIsInThreadGroup(Group, GroupCount, OldQueue->ptiMouse))
              OldQueue->ptiMouse = ptiTo;
           if (OldQueue->ptiKeyboard && IntIsInThreadGroup(Group, GroupCount, OldQueue->ptiKeyboard))
              OldQueue->ptiKeyboard = ptiTo;

           if (OldQueue->QF_flags & QF_MOUSEMOVED)
              IntCoalesceMouseMove(ptiFrom);

           IntLeaveSharedQueue(ptiFrom);
           ptiFrom->MessageQueue = MsqCreateMessageQueue(ptiFrom);
           NewQueue = ptiFrom->MessageQueue;
           if (NewQueue)
              MsqMoveMouseMessages(OldQueue, NewQueue, ptiFrom);
           for (i = 1; NewQueue && i < GroupCount; i++)
           {
              ASSERT(Group[i]->MessageQueue == OldQueue);
              IntLeaveSharedQueue(Group[i]);
              IntJoinQueue(Group[i], NewQueue);
              MsqMoveMouseMessages(OldQueue, NewQueue, Group[i]);
           }
           TRACE("ptiTo E Share count %u\n", OldQueue->cThreads);
           ASSERT(OldQueue->cThreads >= 1);

           if (NewQueue && spwndActive)
           {
              if (IntIsInThreadGroup(Group, GroupCount, spwndActive->head.pti))
              {
                 NewQueue->spwndActive = spwndActive;
                 OldQueue->spwndActive = 0;
                 if (OldQueue == gpqForeground)
                 {
                    Clipped = IntGetSysCursorInfo()->bClipped;
                    IntSetFocusMessageQueue(NULL);
                    IntSetFocusMessageQueue(NewQueue);
                    IntGetSysCursorInfo()->bClipped = Clipped;
                    IntSetForegroundThread(spwndActive->head.pti);
                 }
              }
           }
           if (NewQueue && spwndFocus)
           {
              if (IntIsInThreadGroup(Group, GroupCount, spwndFocus->head.pti))
              {
                 NewQueue->spwndFocus = spwndFocus;
                 OldQueue->spwndFocus = 0;
              }
           }
           if (NewQueue && spwndCapture && IntIsInThreadGroup(Group, GroupCount, spwndCapture->head.pti))
           {
              NewQueue->spwndCapture = spwndCapture;
              OldQueue->spwndCapture = NULL;
           }
           if (bForeground && spwndActive &&
               (spwndActive->head.pti->TIF_flags & TIF_INCLEANUP))
           {
              PTHREADINFO ptiLive = IntIsInThreadGroup(Group, GroupCount, spwndActive->head.pti) ? ptiTo : ptiFrom;
              PWND pwnd = NULL;

              if (!(ptiLive->TIF_flags & TIF_INCLEANUP) && ptiLive->pDeskInfo && ptiLive->pDeskInfo->spwnd)
              {
                 for (pwnd = ptiLive->pDeskInfo->spwnd->spwndChild; pwnd; pwnd = pwnd->spwndNext)
                 {
                    if (pwnd->head.pti == ptiLive && can_activate_window(pwnd))
                       break;
                 }
              }
              if (pwnd)
              {
                 spwndActive->head.pti->MessageQueue->spwndActive = NULL;
                 ptiLive->MessageQueue->spwndActive = pwnd;
                 ptiLive->MessageQueue->spwndFocus = pwnd;
                 IntSetFocusMessageQueue(NULL);
                 IntSetFocusMessageQueue(ptiLive->MessageQueue);
                 IntSetForegroundThread(ptiLive);
              }
           }
           for (i = 0; i < GroupCount; i++)
              OldQueue->iCursorLevel -= Group[i]->iCursorLevel;
        }
    }
    if (Group != GroupBuffer) ExFreePoolWithTag(Group, USERTAG_ATTACHINFO);
    /* Note that key state, which can be ascertained by calls to the GetKeyState
       or GetKeyboardState function, is reset after a call to AttachThreadInput.
       ATM which one?
     */
    RtlCopyMemory(ptiTo->MessageQueue->afKeyState, gafAsyncKeyState, sizeof(gafAsyncKeyState));
    RtlCopyMemory(ptiTo->MessageQueue->afKeyStateSync, gafAsyncKeyState, sizeof(gafAsyncKeyState));

    ptiTo->MessageQueue->msgDblClk.message = 0;

    /* Generate mouse move message */
    msg.message = WM_MOUSEMOVE;
    msg.wParam = UserGetMouseButtonsState();
    msg.lParam = MAKELPARAM(gpsi->ptCursor.x, gpsi->ptCursor.y);
    msg.pt = gpsi->ptCursor;
    co_MsqInsertMouseMessage(&msg, 0, 0, TRUE);

    return STATUS_SUCCESS;
}

NTSTATUS FASTCALL
UserAttachThreadInput(PTHREADINFO ptiFrom, PTHREADINFO ptiTo, BOOL fAttach)
{
    return IntAttachThreadInput(ptiFrom, ptiTo, fAttach, FALSE);
}

BOOL
APIENTRY
NtUserAttachThreadInput(
    IN DWORD idAttach,
    IN DWORD idAttachTo,
    IN BOOL fAttach)
{
  NTSTATUS Status;
  PTHREADINFO pti, ptiTo;
  BOOL Ret = FALSE;

  UserEnterExclusive();
  TRACE("Enter NtUserAttachThreadInput %s\n",(fAttach ? "TRUE" : "FALSE" ));

  pti = IntTID2PTI(UlongToHandle(idAttach));
  ptiTo = IntTID2PTI(UlongToHandle(idAttachTo));

  if ( !pti || !ptiTo )
  {
     TRACE("AttachThreadInput pti or ptiTo NULL.\n");
     if (idAttach != idAttachTo &&
         (pti || IntIsGuiThreadIdInOtherSession(UlongToHandle(idAttach))) &&
         (ptiTo || IntIsGuiThreadIdInOtherSession(UlongToHandle(idAttachTo))))
        EngSetLastError(ERROR_ACCESS_DENIED);
     else
        EngSetLastError(ERROR_INVALID_PARAMETER);
     goto Exit;
  }

  if (fAttach &&
      (IntGetProcessIntegrity(gptiCurrent->ppi->peProcess) < IntGetProcessIntegrity(pti->ppi->peProcess) ||
       IntGetProcessIntegrity(gptiCurrent->ppi->peProcess) < IntGetProcessIntegrity(ptiTo->ppi->peProcess)))
  {
     EngSetLastError(ERROR_ACCESS_DENIED);
     goto Exit;
  }

  Status = UserAttachThreadInput( pti, ptiTo, fAttach);
  if (!NT_SUCCESS(Status))
  {
     TRACE("AttachThreadInput Error Status 0x%x. \n",Status);
     EngSetLastError(RtlNtStatusToDosError(Status));
  }
  else Ret = TRUE;

Exit:
  TRACE("Leave NtUserAttachThreadInput, ret=%d\n",Ret);
  UserLeave();
  return Ret;
}

/*
 * NtUserSendInput
 *
 * Generates input events from software
 */
UINT
APIENTRY
NtUserSendInput(
    UINT nInputs,
    LPINPUT pInput,
    INT cbSize)
{
    PTHREADINFO pti;
    UINT uRet = 0;
    UINT i;

    TRACE("Enter NtUserSendInput\n");
    UserEnterExclusive();

    pti = PsGetCurrentThreadWin32Thread();
    ASSERT(pti);

    if (!pti->rpdesk)
    {
        goto cleanup;
    }

    if (!nInputs || !pInput || cbSize != sizeof(INPUT))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        goto cleanup;
    }

    /*
     * FIXME: Check access rights of the window station
     *        e.g. services running in the service window station cannot block input
     */
    if (!ThreadHasInputAccess(pti) ||
        !IntIsActiveDesktop(pti->rpdesk))
    {
        EngSetLastError(ERROR_ACCESS_DENIED);
        goto cleanup;
    }

    for (i = 0; i < nInputs; i++)
    {
        DWORD Type;
        NTSTATUS Status;

        Status = MmCopyFromCaller(&Type, &pInput[i].type, sizeof(Type));
        if (!NT_SUCCESS(Status))
        {
            SetLastNtError(Status);
            goto cleanup;
        }
        if (Type == INPUT_HARDWARE)
        {
            EngSetLastError(ERROR_CALL_NOT_IMPLEMENTED);
            goto cleanup;
        }
    }

    while (nInputs--)
    {
        INPUT SafeInput;
        NTSTATUS Status;

        Status = MmCopyFromCaller(&SafeInput, pInput++, sizeof(INPUT));
        if (!NT_SUCCESS(Status))
        {
            SetLastNtError(Status);
            goto cleanup;
        }

        switch (SafeInput.type)
        {
            case INPUT_MOUSE:
                if (gpdeskInputDesktop && gpdeskInputDesktop->pDeskInfo)
                    gpdeskInputDesktop->pDeskInfo->LastInputWasMouse = TRUE;
                if (UserSendMouseInput(&SafeInput.mi, TRUE))
                    uRet++;
                break;
            case INPUT_KEYBOARD:
                if (!IntUipiInputAllowed(pti->ppi))
                    uRet++;
                else if (UserSendKeyboardInput(&SafeInput.ki, TRUE))
                    uRet++;
                break;
            default:
                uRet++;
                break;
        }
    }

    if (uRet)
        IntLastInputTick(TRUE);

cleanup:
    TRACE("Leave NtUserSendInput, ret=%u\n", uRet);
    UserLeave();
    return uRet;
}

/* EOF */
