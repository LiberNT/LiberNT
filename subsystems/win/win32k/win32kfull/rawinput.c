/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Raw input: the registrations of the processes, WM_INPUT and its data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_RIDEV_VALID (RIDEV_REMOVE | RIDEV_EXCLUDE | RIDEV_PAGEONLY | RIDEV_INPUTSINK | RIDEV_CAPTUREMOUSE | \
                          RIDEV_APPKEYS | RIDEV_EXINPUTSINK | RIDEV_DEVNOTIFY)
#define W32K_RAW_ALIGN(Size) (((Size) + sizeof(ULONGLONG) - 1) & ~(sizeof(ULONGLONG) - 1))

/* The processes that hold at least one registration */
typedef struct _W32K_RAW_INPUT_SESSION
{
    LIST_ENTRY W32kRawInputProcesses;
} W32K_RAW_INPUT_SESSION;

W32K_DEFINE_SESSION_PART(W32kRawInputSession, W32K_RAW_INPUT_SESSION, NULL);

#define W32kRawInputSessionOf() W32K_FULL_SESSION(W32kRawInputSession, W32K_RAW_INPUT_SESSION)
#define W32kRawInputProcesses (W32kRawInputSessionOf()->W32kRawInputProcesses)

VOID
W32kInitializeRawInput(VOID)
{
    ASSERT(W32kIsUserLockedExclusive());

    InitializeListHead(&W32kRawInputProcesses);
}

static
PRAWINPUTDEVICE
W32kFindRegistration(
    _In_ PW32K_FULL_PROCESS FullProcess,
    _In_ USHORT Page,
    _In_ USHORT Usage)
{
    PRAWINPUTDEVICE Entry;
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    for (Index = 0; Index < FullProcess->RawInputCount; Index++)
    {
        Entry = &FullProcess->RawInputDevices[Index];
        if (Entry->usUsagePage != Page || (Entry->dwFlags & RIDEV_EXMODEMASK) == RIDEV_PAGEONLY ||
            Entry->usUsage != Usage)
            continue;
        return ((Entry->dwFlags & RIDEV_EXMODEMASK) == RIDEV_EXCLUDE) ? NULL : Entry;
    }
    for (Index = 0; Index < FullProcess->RawInputCount; Index++)
    {
        Entry = &FullProcess->RawInputDevices[Index];
        if (Entry->usUsagePage == Page && (Entry->dwFlags & RIDEV_EXMODEMASK) == RIDEV_PAGEONLY)
            return Entry;
    }
    return NULL;
}

static
PW32K_PROCESS
W32kForegroundProcess(
    _Out_ PW32K_INPUT_QUEUE *Input)
{
    PW32K_INPUT_QUEUE Foreground = W32kGetForegroundInputQueue();
    PW32K_WINDOW Active = (Foreground != NULL) ? (PW32K_WINDOW)Foreground->Active : NULL;

    ASSERT(W32kIsUserLocked());

    *Input = Foreground;
    return (Active != NULL && Active->Thread != NULL) ? Active->Thread->Process : NULL;
}

static
PW32K_WINDOW
W32kRawInputReceiver(
    _In_ PW32K_FULL_PROCESS FullProcess,
    _In_ USHORT Page,
    _In_ USHORT Usage,
    _In_opt_ PW32K_PROCESS Foreground,
    _In_opt_ PW32K_INPUT_QUEUE ForegroundInput,
    _In_ BOOLEAN ForegroundRegistered,
    _Out_ WPARAM *Code,
    _Out_ PBOOLEAN NoLegacy)
{
    PRAWINPUTDEVICE Registration;
    PW32K_WINDOW Target;

    ASSERT(W32kIsUserLocked());

    *Code = RIM_INPUTSINK;
    *NoLegacy = FALSE;
    Registration = W32kFindRegistration(FullProcess, Page, Usage);
    if (Registration == NULL)
        return NULL;

    if (FullProcess->Process == Foreground)
    {
        ASSERT(ForegroundInput != NULL);
        if (Registration->hwndTarget != NULL)
            Target = W32kValidateWindow(Registration->hwndTarget);
        else if (ForegroundInput->Focus != NULL)
            Target = (PW32K_WINDOW)ForegroundInput->Focus;
        else
            Target = (PW32K_WINDOW)ForegroundInput->Active;
        *Code = RIM_INPUT;
        *NoLegacy = (Registration->dwFlags & RIDEV_EXMODEMASK) == RIDEV_NOLEGACY;
        return Target;
    }
    if (!(Registration->dwFlags & RIDEV_INPUTSINK) &&
        (!(Registration->dwFlags & RIDEV_EXINPUTSINK) || ForegroundRegistered))
        return NULL;
    /* A window of a desktop that is not shown gets no input in the background */
    Target = W32kValidateWindow(Registration->hwndTarget);
    return (Target != NULL && Target->Desktop == W32kGetInputDesktop()) ? Target : NULL;
}

static
BOOLEAN
W32kForegroundRegistered(
    _In_opt_ PW32K_PROCESS Foreground,
    _In_ USHORT Page,
    _In_ USHORT Usage)
{
    PW32K_FULL_PROCESS FullProcess = (Foreground != NULL) ? W32kFullProcess(Foreground) : NULL;

    return FullProcess != NULL && W32kFindRegistration(FullProcess, Page, Usage) != NULL;
}

BOOLEAN
W32kRawKeyboardReceiver(
    _In_ PW32K_PROCESS W32Process)
{
    PW32K_FULL_PROCESS FullProcess = W32kFullProcess(W32Process);
    PW32K_INPUT_QUEUE ForegroundInput;
    PW32K_PROCESS Foreground;
    BOOLEAN NoLegacy;
    WPARAM Code;

    ASSERT(W32kIsUserLocked());

    if (FullProcess == NULL || FullProcess->RawInputCount == 0)
        return FALSE;
    Foreground = W32kForegroundProcess(&ForegroundInput);
    return W32kRawInputReceiver(FullProcess, W32K_RAW_USAGE_PAGE_GENERIC, W32K_RAW_USAGE_KEYBOARD, Foreground,
                                ForegroundInput,
                                W32kForegroundRegistered(Foreground, W32K_RAW_USAGE_PAGE_GENERIC, W32K_RAW_USAGE_KEYBOARD),
                                &Code, &NoLegacy) != NULL;
}

static
VOID
W32kPostRawInput(
    _In_ PW32K_WINDOW Target,
    _In_ DWORD Type,
    _In_opt_ HANDLE Device,
    _In_ WPARAM Code,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ ULONG Size,
    _In_ DWORD Time)
{
    PW32K_INPUT_MESSAGE Entry;
    PW32K_RAW_INPUT RawInput;
    HANDLE Handle;
    POINT Point;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Type == RIM_TYPEHID || Size <= sizeof(RawInput->Data));
    ASSERT(Size <= MAXULONG - FIELD_OFFSET(W32K_RAW_INPUT, Data));
    ASSERT(Code == RIM_INPUT || Code == RIM_INPUTSINK);

    if (W32kWindowInput(Target) == NULL)
        return;
    RawInput = W32kCreateUserObject(W32kUserRawInput, max(sizeof(*RawInput), FIELD_OFFSET(W32K_RAW_INPUT, Data) + Size),
                                    Target->Thread, &Handle);
    if (RawInput == NULL)
        return;
    RawInput->Head.dwType = Type;
    RawInput->Head.dwSize = FIELD_OFFSET(RAWINPUT, data) + Size;
    RawInput->Head.hDevice = Device;
    RawInput->Head.wParam = Code;
    RtlCopyMemory(&RawInput->Data, Data, Size);

    W32kGetCursorPosition(&Point);
    Entry = W32kPostInputMessage(Target, WM_INPUT, Code, (LPARAM)Handle, Time, Point, 0, 0, QS_RAWINPUT, NULL);
    if (Entry == NULL)
    {
        W32kDestroyUserObject(RawInput);
        return;
    }
    ASSERT(Entry->RawInput == NULL);
    W32kReferenceUserObject(RawInput);
    Entry->RawInput = RawInput;
}

static
BOOLEAN
W32kDeliverRawInputUsage(
    _In_ DWORD Type,
    _In_ USHORT Page,
    _In_ USHORT Usage,
    _In_opt_ HANDLE Device,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ ULONG Size,
    _In_ DWORD Time)
{
    PW32K_INPUT_QUEUE ForegroundInput;
    PW32K_FULL_PROCESS FullProcess;
    PW32K_PROCESS Foreground;
    BOOLEAN ForegroundRegistered;
    BOOLEAN NoLegacy = FALSE;
    BOOLEAN Suppress;
    PW32K_WINDOW Target;
    PLIST_ENTRY Link;
    WPARAM Code;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Type == RIM_TYPEKEYBOARD || Type == RIM_TYPEMOUSE || Type == RIM_TYPEHID);

    if (IsListEmpty(&W32kRawInputProcesses))
        return FALSE;
    Foreground = W32kForegroundProcess(&ForegroundInput);
    ForegroundRegistered = W32kForegroundRegistered(Foreground, Page, Usage);
    for (Link = W32kRawInputProcesses.Flink; Link != &W32kRawInputProcesses; Link = Link->Flink)
    {
        FullProcess = CONTAINING_RECORD(Link, W32K_FULL_PROCESS, RawInputLink);
        ASSERT(FullProcess->RawInputCount != 0);
        Target = W32kRawInputReceiver(FullProcess, Page, Usage, Foreground, ForegroundInput, ForegroundRegistered,
                                      &Code, &Suppress);
        if (Target == NULL)
            continue;
        if (Suppress)
            NoLegacy = TRUE;
        W32kPostRawInput(Target, Type, Device, Code, Data, Size, Time);
    }
    return NoLegacy;
}

/* Whether RIDEV_NOLEGACY takes the keyboard messages, for a key that no raw input tells of */
BOOLEAN
W32kLegacyKeysSuppressed(VOID)
{
    PW32K_INPUT_QUEUE ForegroundInput;
    PW32K_FULL_PROCESS FullProcess;
    PW32K_PROCESS Foreground;
    BOOLEAN ForegroundRegistered;
    BOOLEAN Suppress;
    PLIST_ENTRY Link;
    WPARAM Code;

    ASSERT(W32kIsUserLockedExclusive());

    if (IsListEmpty(&W32kRawInputProcesses))
        return FALSE;
    Foreground = W32kForegroundProcess(&ForegroundInput);
    ForegroundRegistered = W32kForegroundRegistered(Foreground, W32K_RAW_USAGE_PAGE_GENERIC, W32K_RAW_USAGE_KEYBOARD);
    for (Link = W32kRawInputProcesses.Flink; Link != &W32kRawInputProcesses; Link = Link->Flink)
    {
        FullProcess = CONTAINING_RECORD(Link, W32K_FULL_PROCESS, RawInputLink);
        if (W32kRawInputReceiver(FullProcess, W32K_RAW_USAGE_PAGE_GENERIC, W32K_RAW_USAGE_KEYBOARD, Foreground,
                                 ForegroundInput, ForegroundRegistered, &Code, &Suppress) != NULL && Suppress)
            return TRUE;
    }
    return FALSE;
}

BOOLEAN
W32kDeliverRawInput(
    _In_ DWORD Type,
    _In_opt_ HANDLE Device,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ ULONG Size,
    _In_ DWORD Time)
{
    ASSERT(Type == RIM_TYPEKEYBOARD || Type == RIM_TYPEMOUSE);

    return W32kDeliverRawInputUsage(Type, W32K_RAW_USAGE_PAGE_GENERIC,
                                    (Type == RIM_TYPEKEYBOARD) ? W32K_RAW_USAGE_KEYBOARD : W32K_RAW_USAGE_MOUSE, Device,
                                    Data, Size, Time);
}

/* RIDEV_NOLEGACY means nothing to a HID collection: it has no legacy messages */
VOID
W32kDeliverRawHid(
    _In_ USHORT Page,
    _In_ USHORT Usage,
    _In_ HANDLE Device,
    _In_reads_bytes_(Size) const RAWHID *Data,
    _In_ ULONG Size,
    _In_ DWORD Time)
{
    ASSERT(Size >= FIELD_OFFSET(RAWHID, bRawData));
    ASSERT(Size - FIELD_OFFSET(RAWHID, bRawData) == (ULONGLONG)Data->dwSizeHid * Data->dwCount);

    W32kDeliverRawInputUsage(RIM_TYPEHID, Page, Usage, Device, Data, Size, Time);
}

VOID
W32kReleaseRawInput(
    _In_opt_ PVOID RawInput)
{
    PW32K_RAW_INPUT Object = RawInput;

    ASSERT(W32kIsUserLockedExclusive());

    if (Object == NULL)
        return;
    W32kDestroyUserObject(Object);
    W32kDereferenceUserObject(Object);
}

VOID
W32kSetCurrentRawInput(
    _Inout_ PW32K_QUEUE Queue,
    _In_opt_ PVOID RawInput)
{
    PVOID Previous = Queue->CurrentRawInput;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Previous == NULL || Previous != RawInput);

    Queue->CurrentRawInput = RawInput;
    W32kReleaseRawInput(Previous);
}

static
VOID
W32kUnlinkRawInputProcess(
    _Inout_ PW32K_FULL_PROCESS FullProcess)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(FullProcess->RawInputCount == 0);

    if (FullProcess->RawInputDevices != NULL)
    {
        ExFreePoolWithTag(FullProcess->RawInputDevices, W32K_TAG_RAW_INPUT);
        FullProcess->RawInputDevices = NULL;
    }
    if (!IsListEmpty(&FullProcess->RawInputLink))
    {
        RemoveEntryList(&FullProcess->RawInputLink);
        InitializeListHead(&FullProcess->RawInputLink);
    }
}

VOID
W32kRawInputProcessExit(
    _Inout_ PW32K_FULL_PROCESS FullProcess)
{
    ASSERT(W32kIsUserLockedExclusive());

    FullProcess->RawInputCount = 0;
    W32kUnlinkRawInputProcess(FullProcess);
}

static
ULONG
W32kRegistrationIndex(
    _In_ PW32K_FULL_PROCESS FullProcess,
    _In_ const RAWINPUTDEVICE *Device,
    _Out_ PBOOLEAN Found)
{
    PRAWINPUTDEVICE Entry;
    ULONG Index;

    for (Index = 0; Index < FullProcess->RawInputCount; Index++)
    {
        Entry = &FullProcess->RawInputDevices[Index];
        if (Entry->usUsagePage == Device->usUsagePage && Entry->usUsage == Device->usUsage)
        {
            *Found = TRUE;
            return Index;
        }
        if (Entry->usUsagePage > Device->usUsagePage ||
            (Entry->usUsagePage == Device->usUsagePage && Entry->usUsage > Device->usUsage))
            break;
    }
    *Found = FALSE;
    return Index;
}

static
BOOLEAN
W32kApplyRegistration(
    _Inout_ PW32K_FULL_PROCESS FullProcess,
    _In_ const RAWINPUTDEVICE *Device)
{
    PRAWINPUTDEVICE Grown;
    BOOLEAN Found;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    Index = W32kRegistrationIndex(FullProcess, Device, &Found);
    ASSERT(Index <= FullProcess->RawInputCount);
    if (Device->dwFlags & RIDEV_REMOVE)
    {
        if (!Found)
            return TRUE;
        RtlMoveMemory(&FullProcess->RawInputDevices[Index], &FullProcess->RawInputDevices[Index + 1],
                      (FullProcess->RawInputCount - Index - 1) * sizeof(RAWINPUTDEVICE));
        FullProcess->RawInputCount--;
        if (FullProcess->RawInputCount == 0)
            W32kUnlinkRawInputProcess(FullProcess);
        return TRUE;
    }
    if (Found)
    {
        FullProcess->RawInputDevices[Index] = *Device;
        return TRUE;
    }

    Grown = ExAllocatePoolZero(PagedPool, (FullProcess->RawInputCount + 1) * sizeof(RAWINPUTDEVICE), W32K_TAG_RAW_INPUT);
    if (Grown == NULL)
        return FALSE;
    if (FullProcess->RawInputDevices != NULL)
    {
        RtlCopyMemory(Grown, FullProcess->RawInputDevices, Index * sizeof(RAWINPUTDEVICE));
        RtlCopyMemory(&Grown[Index + 1], &FullProcess->RawInputDevices[Index],
                      (FullProcess->RawInputCount - Index) * sizeof(RAWINPUTDEVICE));
        ExFreePoolWithTag(FullProcess->RawInputDevices, W32K_TAG_RAW_INPUT);
    }
    Grown[Index] = *Device;
    FullProcess->RawInputDevices = Grown;
    if (FullProcess->RawInputCount++ == 0)
    {
        ASSERT(IsListEmpty(&FullProcess->RawInputLink));
        InsertTailList(&W32kRawInputProcesses, &FullProcess->RawInputLink);
    }
    return TRUE;
}

static
DWORD
W32kCheckRegistration(
    _In_ const RAWINPUTDEVICE *Device)
{
    PW32K_WINDOW Target;

    ASSERT(W32kIsUserLocked());

    if (Device->dwFlags & ~W32K_RIDEV_VALID)
        return ERROR_INVALID_FLAGS;
    if (Device->dwFlags & RIDEV_REMOVE)
        return (Device->hwndTarget != NULL) ? ERROR_INVALID_PARAMETER : ERROR_SUCCESS;
    if ((Device->dwFlags & (RIDEV_INPUTSINK | RIDEV_EXINPUTSINK)) && Device->hwndTarget == NULL)
        return ERROR_INVALID_PARAMETER;
    /* The desktop window has no thread that could take the input */
    Target = W32kValidateWindow(Device->hwndTarget);
    if (Device->hwndTarget != NULL &&
        (Target == NULL || Target->Thread == NULL || Target->Thread->Process != W32kGetCurrentProcess()))
    {
        return ERROR_INVALID_PARAMETER;
    }
    /* FIXME: the last error of the combinations the RAWINPUTDEVICE documentation forbids stands in until measured */
    if ((Device->dwFlags & RIDEV_EXMODEMASK) == RIDEV_PAGEONLY && Device->usUsage != 0)
        return ERROR_INVALID_PARAMETER;
    /* RIDEV_CAPTUREMOUSE and RIDEV_NOHOTKEYS share a bit: it needs RIDEV_NOLEGACY only for a mouse */
    if (Device->usUsagePage == W32K_RAW_USAGE_PAGE_GENERIC && Device->usUsage == W32K_RAW_USAGE_MOUSE &&
        (Device->dwFlags & RIDEV_CAPTUREMOUSE) && (Device->dwFlags & RIDEV_EXMODEMASK) != RIDEV_NOLEGACY)
    {
        return ERROR_INVALID_PARAMETER;
    }
    if (Device->usUsagePage == W32K_RAW_USAGE_PAGE_GENERIC && Device->usUsage == W32K_RAW_USAGE_KEYBOARD &&
        (Device->dwFlags & RIDEV_APPKEYS) && (Device->dwFlags & RIDEV_EXMODEMASK) != RIDEV_NOLEGACY)
    {
        return ERROR_INVALID_PARAMETER;
    }
    return ERROR_SUCCESS;
}

BOOL
NTAPI
NtUserRegisterRawInputDevices(
    _In_reads_(Count) const RAWINPUTDEVICE *Devices,
    _In_ UINT Count,
    _In_ UINT Size)
{
    PW32K_FULL_PROCESS FullProcess;
    PRAWINPUTDEVICE Captured;
    PW32K_THREAD W32Thread;
    PW32K_WINDOW Target;
    NTSTATUS Status = STATUS_SUCCESS;
    DWORD Error = ERROR_SUCCESS;
    UINT Index;

    PAGED_CODE();

    if (Size != sizeof(RAWINPUTDEVICE) || Count == 0 || Devices == NULL || Count > MAXULONG / sizeof(RAWINPUTDEVICE))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Captured = ExAllocatePoolZero(PagedPool, (SIZE_T)Count * sizeof(RAWINPUTDEVICE), W32K_TAG_RAW_INPUT);
    if (Captured == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForRead(Devices, (SIZE_T)Count * sizeof(RAWINPUTDEVICE), sizeof(ULONG));
        RtlCopyMemory(Captured, Devices, (SIZE_T)Count * sizeof(RAWINPUTDEVICE));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Captured, W32K_TAG_RAW_INPUT);
        W32kSetLastNtError(Status);
        return FALSE;
    }

    W32kEnterUserExclusive();
    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL || !NT_SUCCESS(W32kEnsureThreadState(W32Thread)))
        Error = ERROR_NOT_ENOUGH_MEMORY;
    for (Index = 0; Index < Count && Error == ERROR_SUCCESS; Index++)
        Error = W32kCheckRegistration(&Captured[Index]);
    if (Error == ERROR_SUCCESS)
    {
        FullProcess = W32kFullProcess(W32Thread->Process);
        ASSERT(FullProcess != NULL);
        for (Index = 0; Index < Count; Index++)
        {
            if (!W32kApplyRegistration(FullProcess, &Captured[Index]))
            {
                /* FIXME: a registration that runs out of memory keeps the entries applied before it */
                Error = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }
            if ((Captured[Index].dwFlags & (RIDEV_REMOVE | RIDEV_DEVNOTIFY)) != RIDEV_DEVNOTIFY ||
                Captured[Index].hwndTarget == NULL)
                continue;
            Target = W32kValidateWindow(Captured[Index].hwndTarget);
            if (Target != NULL)
                W32kPostRawDeviceArrivals(Target, &Captured[Index]);
        }
    }
    W32kLeaveUser();
    ExFreePoolWithTag(Captured, W32K_TAG_RAW_INPUT);

    if (Error != ERROR_SUCCESS)
    {
        W32kSetLastError(Error);
        return FALSE;
    }
    return TRUE;
}

UINT
NTAPI
NtUserGetRegisteredRawInputDevices(
    _Out_writes_opt_(*Count) PRAWINPUTDEVICE Devices,
    _Inout_ PUINT Count,
    _In_ UINT Size)
{
    PW32K_FULL_PROCESS FullProcess;
    PRAWINPUTDEVICE Copy = NULL;
    PW32K_PROCESS W32Process;
    NTSTATUS Status = STATUS_SUCCESS;
    UINT Capacity = 0;
    UINT Registered = 0;

    PAGED_CODE();

    if (Size != sizeof(RAWINPUTDEVICE))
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
    if (Devices != NULL && Capacity == 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return (UINT)-1;
    }

    W32kEnterUserShared();
    W32Process = W32kGetCurrentProcess();
    FullProcess = (W32Process != NULL) ? W32kFullProcess(W32Process) : NULL;
    if (FullProcess != NULL)
        Registered = FullProcess->RawInputCount;
    if (Devices != NULL && Registered != 0 && Capacity >= Registered)
    {
        Copy = ExAllocatePoolZero(PagedPool, Registered * sizeof(RAWINPUTDEVICE), W32K_TAG_RAW_INPUT);
        if (Copy != NULL)
            RtlCopyMemory(Copy, FullProcess->RawInputDevices, Registered * sizeof(RAWINPUTDEVICE));
    }
    W32kLeaveUser();

    _SEH2_TRY
    {
        if (Devices == NULL || Capacity < Registered)
        {
            ProbeForWrite(Count, sizeof(*Count), sizeof(ULONG));
            *Count = Registered;
        }
        else if (Copy != NULL)
        {
            ProbeForWrite(Devices, Registered * sizeof(RAWINPUTDEVICE), sizeof(ULONG));
            RtlCopyMemory(Devices, Copy, Registered * sizeof(RAWINPUTDEVICE));
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (Copy != NULL)
        ExFreePoolWithTag(Copy, W32K_TAG_RAW_INPUT);

    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return (UINT)-1;
    }
    if (Devices == NULL)
        return 0;
    if (Capacity < Registered)
    {
        W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
        return (UINT)-1;
    }
    if (Registered != 0 && Copy == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return (UINT)-1;
    }
    return Registered;
}

static
PW32K_RAW_INPUT
W32kValidateRawInput(
    _In_opt_ HRAWINPUT Handle)
{
    PW32K_RAW_INPUT RawInput;

    ASSERT(W32kIsUserLocked());

    RawInput = W32kValidateUserHandle(Handle, W32kUserRawInput);
    if (RawInput == NULL || RawInput->Header.Owner != W32kGetCurrentThread())
        return NULL;
    return RawInput;
}

UINT
NTAPI
NtUserGetRawInputData(
    _In_ HRAWINPUT Handle,
    _In_ UINT Command,
    _Out_writes_bytes_opt_(*Size) PVOID Data,
    _Inout_ PUINT Size,
    _In_ UINT HeaderSize)
{
    PW32K_RAW_INPUT RawInput;
    NTSTATUS Status = STATUS_SUCCESS;
    PUCHAR Copy = NULL;
    UINT Capacity = 0;
    UINT Needed;

    PAGED_CODE();

    if (HeaderSize != sizeof(RAWINPUTHEADER) || (Command != RID_INPUT && Command != RID_HEADER))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return (UINT)-1;
    }
    if (Size == NULL)
    {
        W32kSetLastError(ERROR_NOACCESS);
        return (UINT)-1;
    }
    _SEH2_TRY
    {
        ProbeForRead(Size, sizeof(*Size), sizeof(ULONG));
        Capacity = *Size;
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
    RawInput = W32kValidateRawInput(Handle);
    if (RawInput == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return (UINT)-1;
    }
    Needed = (Command == RID_HEADER) ? sizeof(RAWINPUTHEADER) : RawInput->Head.dwSize;
    ASSERT(Needed >= sizeof(RAWINPUTHEADER));
    if (Data != NULL && Capacity >= Needed)
    {
        Copy = ExAllocatePoolZero(PagedPool, Needed, W32K_TAG_RAW_INPUT);
        if (Copy != NULL)
        {
            RtlCopyMemory(Copy, &RawInput->Head, sizeof(RAWINPUTHEADER));
            RtlCopyMemory(Copy + FIELD_OFFSET(RAWINPUT, data), &RawInput->Data, Needed - FIELD_OFFSET(RAWINPUT, data));
        }
    }
    W32kLeaveUser();
    C_ASSERT(FIELD_OFFSET(RAWINPUT, data) == sizeof(RAWINPUTHEADER));

    if (Data != NULL && Capacity >= Needed && Copy == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return (UINT)-1;
    }
    _SEH2_TRY
    {
        if (Data == NULL)
        {
            ProbeForWrite(Size, sizeof(*Size), sizeof(ULONG));
            *Size = Needed;
        }
        else if (Copy != NULL)
        {
            ProbeForWrite(Data, Needed, sizeof(ULONG));
            RtlCopyMemory(Data, Copy, Needed);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (Copy != NULL)
        ExFreePoolWithTag(Copy, W32K_TAG_RAW_INPUT);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return (UINT)-1;
    }
    if (Data == NULL)
        return 0;
    if (Capacity < Needed)
    {
        W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
        return (UINT)-1;
    }
    return Needed;
}

static
PW32K_INPUT_MESSAGE
W32kNextRawInputMessage(
    _In_ PW32K_QUEUE Queue,
    _In_opt_ PLIST_ENTRY After)
{
    PW32K_INPUT_QUEUE Input = Queue->Input;
    PW32K_INPUT_MESSAGE Entry;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLocked());
    ASSERT(Input != NULL);

    for (Link = (After != NULL) ? After->Flink : Input->Messages.Flink; Link != &Input->Messages; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, W32K_INPUT_MESSAGE, Link);
        if (Entry->Thread == Queue->Thread && Entry->WakeBit == QS_RAWINPUT && !Entry->Busy && !Entry->Dead)
        {
            ASSERT(Entry->RawInput != NULL);
            return Entry;
        }
    }
    return NULL;
}

UINT
NTAPI
NtUserGetRawInputBuffer(
    _Out_writes_bytes_opt_(*Size) PRAWINPUT Data,
    _Inout_ PUINT Size,
    _In_ UINT HeaderSize)
{
    PW32K_INPUT_MESSAGE Entry;
    PW32K_INPUT_MESSAGE Next;
    PW32K_RAW_INPUT RawInput;
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;
    NTSTATUS Status = STATUS_SUCCESS;
    PUCHAR Copy = NULL;
    UINT Capacity = 0;
    UINT Usable;
    UINT Offset = 0;
    UINT Count = 0;
    UINT Wanted = 0;
    UINT Result = 0;

    PAGED_CODE();

    if (HeaderSize != sizeof(RAWINPUTHEADER) || Size == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return (UINT)-1;
    }
    _SEH2_TRY
    {
        ProbeForRead(Size, sizeof(*Size), sizeof(ULONG));
        Capacity = *Size;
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
    if (Data != NULL && Capacity != 0)
    {
        Copy = ExAllocatePoolZero(PagedPool, Capacity, W32K_TAG_RAW_INPUT);
        if (Copy == NULL)
        {
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return (UINT)-1;
        }
    }

    W32kEnterUserExclusive();
    W32Thread = W32kGetCurrentThread();
    Queue = (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;
    Entry = (Queue != NULL) ? W32kNextRawInputMessage(Queue, NULL) : NULL;
    Usable = Capacity & ~(UINT)(sizeof(ULONG_PTR) - 1);
    while (Data != NULL && Entry != NULL)
    {
        RawInput = Entry->RawInput;
        ASSERT(RawInput->Head.dwSize >= sizeof(RAWINPUTHEADER));
        if (Copy == NULL || Offset > Usable || Usable - Offset < RawInput->Head.dwSize)
            break;
        RtlCopyMemory(Copy + Offset, &RawInput->Head, sizeof(RAWINPUTHEADER));
        RtlCopyMemory(Copy + Offset + FIELD_OFFSET(RAWINPUT, data), &RawInput->Data,
                      RawInput->Head.dwSize - FIELD_OFFSET(RAWINPUT, data));
        Offset += (UINT)W32K_RAW_ALIGN(RawInput->Head.dwSize);
        Count++;
        Next = W32kNextRawInputMessage(Queue, &Entry->Link);
        W32kFreeInputMessage(Entry);
        Entry = Next;
    }
    if (Count != 0)
        W32kClearQueueBits(Queue, QS_RAWINPUT & ~W32kInputMessageBits(Queue));
    if (Entry != NULL)
        Wanted = ((PW32K_RAW_INPUT)Entry->RawInput)->Head.dwSize;
    else if (Count != 0)
        Wanted = sizeof(RAWINPUT);
    W32kLeaveUser();

    /* A buffer without room for one more input is too small, even when it took all that was there */
    if (Data == NULL || Wanted == 0)
    {
        Capacity = (Data == NULL) ? Wanted : 0;
    }
    else if (Capacity <= Wanted)
    {
        Capacity = Wanted;
        Result = (UINT)-1;
    }
    else
    {
        Result = Count;
    }

    _SEH2_TRY
    {
        if (Count != 0)
        {
            ProbeForWrite(Data, min(Offset, Usable), sizeof(ULONG));
            RtlCopyMemory(Data, Copy, min(Offset, Usable));
        }
        ProbeForWrite(Size, sizeof(*Size), sizeof(ULONG));
        *Size = Capacity;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (Copy != NULL)
        ExFreePoolWithTag(Copy, W32K_TAG_RAW_INPUT);

    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return (UINT)-1;
    }
    if (Result == (UINT)-1)
        W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
    return Result;
}

VOID
W32kNotifyRawDevice(
    _In_ HANDLE Device,
    _In_ USHORT Page,
    _In_ USHORT Usage,
    _In_ WPARAM Change)
{
    PW32K_FULL_PROCESS FullProcess;
    PRAWINPUTDEVICE Registration;
    PW32K_WINDOW Target;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Change == GIDC_ARRIVAL || Change == GIDC_REMOVAL);

    for (Link = W32kRawInputProcesses.Flink; Link != &W32kRawInputProcesses; Link = Link->Flink)
    {
        FullProcess = CONTAINING_RECORD(Link, W32K_FULL_PROCESS, RawInputLink);
        Registration = W32kFindRegistration(FullProcess, Page, Usage);
        if (Registration == NULL || !(Registration->dwFlags & RIDEV_DEVNOTIFY))
            continue;
        Target = W32kValidateWindow(Registration->hwndTarget);
        if (Target != NULL && W32kWindowQueue(Target) != NULL)
            W32kPostMessage(W32kWindowQueue(Target), W32kWindowHandle(Target), WM_INPUT_DEVICE_CHANGE, Change,
                            (LPARAM)Device);
    }
}
