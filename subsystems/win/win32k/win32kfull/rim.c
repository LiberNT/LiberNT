/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The raw input manager services: input readers, input observers and the device queries of rimext.h
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include <ntddkbd.h>
#include <ntddmou.h>
#include <hidclass.h>
#include <hidpddi.h>
#include <rimext.h>
#include <devpkey.h>
#include "rawdev.h"

#define W32K_RIM_MAX_FRAMES 64
#define W32K_RIM_MAX_USAGES 64
#define W32K_RIM_MAX_OBSERVER_BUFFER 0x10000
#define W32K_RIM_MAX_CONTROL_BUFFER 0x10000
#define W32K_RIM_MAX_PROPERTY 0x1000

typedef struct _W32K_RIM_CHANGE
{
    LIST_ENTRY Link;
    HANDLE Device;
    DWORD Code;
    DWORD DeviceType;
    DWORD InputType;
    USHORT Usage;
    USHORT Page;
} W32K_RIM_CHANGE, *PW32K_RIM_CHANGE;

typedef struct _W32K_RIM_FRAME
{
    LIST_ENTRY Link;
    HANDLE Device;
    DWORD InputType;
    ULONG Bytes;
    UCHAR Data[ANYSIZE_ARRAY];
} W32K_RIM_FRAME, *PW32K_RIM_FRAME;

/* A buffer RIMReadInput allocated in the reader's process, which RIMFreeInputBuffer gives back */
typedef struct _W32K_RIM_BUFFER
{
    LIST_ENTRY Link;
    PVOID Base;
} W32K_RIM_BUFFER, *PW32K_RIM_BUFFER;

typedef struct _W32K_RIM
{
    LIST_ENTRY Link;
    HANDLE Handle;
    PW32K_PROCESS Process;
    DWORD InputTypes;
    ULONG UsageCount;
    PRIM_USAGE_AND_PAGE Usages;
    UNICODE_STRING DeviceName;
    PKEVENT PnpEvent;
    PVOID Timer;
    PKSEMAPHORE AsyncWork;
    PVOID Context;
    PVOID Callback;
    LIST_ENTRY Changes;
    LIST_ENTRY Frames;
    ULONG FrameCount;
    LIST_ENTRY Buffers;
    PKEVENT ReadEvent;
} W32K_RIM, *PW32K_RIM;

typedef struct _W32K_RIM_OBSERVER
{
    LIST_ENTRY Link;
    HANDLE Handle;
    PW32K_PROCESS Process;
    PKEVENT Ready;
    DWORD InputType;
    DWORD Page;
    DWORD Usage;
    DWORD Flags;
    PMDL Mdl;
    PUCHAR System;
    PUCHAR User;
    ULONG Size;
    BOOLEAN Armed;
    BOOLEAN Dropped;
} W32K_RIM_OBSERVER, *PW32K_RIM_OBSERVER;

typedef struct _W32K_RIM_SESSION
{
    LIST_ENTRY W32kRims;
    LIST_ENTRY W32kRimObservers;
    ULONG_PTR W32kRimSerial;
    BOOLEAN W32kRimTestMode;
    ULONG W32kRimDeadzoneRotation;
} W32K_RIM_SESSION;

static
VOID
NTAPI
W32kInitializeRimSession(
    _Inout_ PVOID Part)
{
    W32K_RIM_SESSION *Session = Part;

    InitializeListHead(&Session->W32kRims);
    InitializeListHead(&Session->W32kRimObservers);
}

W32K_DEFINE_SESSION_PART(W32kRimSession, W32K_RIM_SESSION, W32kInitializeRimSession);

#define W32kRimSessionOf() W32K_FULL_SESSION(W32kRimSession, W32K_RIM_SESSION)
#define W32kRims (W32kRimSessionOf()->W32kRims)
#define W32kRimObservers (W32kRimSessionOf()->W32kRimObservers)
#define W32kRimSerial (W32kRimSessionOf()->W32kRimSerial)
#define W32kRimTestMode (W32kRimSessionOf()->W32kRimTestMode)
#define W32kRimDeadzoneRotation (W32kRimSessionOf()->W32kRimDeadzoneRotation)

static
DWORD
W32kRimInputType(
    _In_ const W32K_RAW_DEVICE *Device)
{
    switch (Device->Info.dwType)
    {
        case RIM_TYPEMOUSE:
            return RIM_INPUT_TYPE_MOUSE;
        case RIM_TYPEKEYBOARD:
            return RIM_INPUT_TYPE_KEYBOARD;
        default:
            break;
    }
    ASSERT(Device->Info.dwType == RIM_TYPEHID);
    if (Device->Info.hid.usUsagePage == HID_USAGE_PAGE_DIGITIZER)
    {
        switch (Device->Info.hid.usUsage)
        {
            case HID_USAGE_DIGITIZER_PEN:
                return RIM_INPUT_TYPE_HID_PEN;
            case HID_USAGE_DIGITIZER_TOUCH_SCREEN:
                return RIM_INPUT_TYPE_HID_TCH;
            case HID_USAGE_DIGITIZER_TOUCH_PAD:
                return RIM_INPUT_TYPE_HID_PTP;
            default:
                break;
        }
    }
    return RIM_INPUT_TYPE_HID_GEN;
}

static
VOID
W32kRimDeviceUsage(
    _In_ const W32K_RAW_DEVICE *Device,
    _Out_ PUSHORT Page,
    _Out_ PUSHORT Usage)
{
    if (Device->Info.dwType == RIM_TYPEHID)
    {
        *Page = Device->Info.hid.usUsagePage;
        *Usage = Device->Info.hid.usUsage;
        return;
    }
    *Page = HID_USAGE_PAGE_GENERIC;
    *Usage = (Device->Info.dwType == RIM_TYPEKEYBOARD) ? HID_USAGE_GENERIC_KEYBOARD : HID_USAGE_GENERIC_MOUSE;
}

static
BOOLEAN
W32kRimCovers(
    _In_ const W32K_RIM *Rim,
    _In_ const W32K_RAW_DEVICE *Device)
{
    USHORT Usage;
    USHORT Page;
    ULONG Index;

    if (!(Rim->InputTypes & W32kRimInputType(Device)))
        return FALSE;
    if (Rim->DeviceName.Length != 0 && !W32kRawDeviceHasName(Device, &Rim->DeviceName))
        return FALSE;
    if (Rim->UsageCount == 0)
        return TRUE;
    W32kRimDeviceUsage(Device, &Page, &Usage);
    for (Index = 0; Index < Rim->UsageCount; Index++)
    {
        if (Rim->Usages[Index].UsagePage == Page && Rim->Usages[Index].Usage == Usage)
            return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
W32kRimObserverCovers(
    _In_ const W32K_RIM_OBSERVER *Observer,
    _In_ const W32K_RAW_DEVICE *Device)
{
    USHORT Usage;
    USHORT Page;

    if (!(Observer->InputType & W32kRimInputType(Device)))
        return FALSE;
    W32kRimDeviceUsage(Device, &Page, &Usage);
    return (Observer->Page == 0 || Observer->Page == Page) && (Observer->Usage == 0 || Observer->Usage == Usage);
}

static
HANDLE
W32kRimNewHandle(VOID)
{
    ASSERT(W32kIsUserLockedExclusive());

    W32kRimSerial++;
    if (W32kRimSerial == 0 || (W32kRimSerial << 2) == 0)
        W32kRimSerial = 1;
    return (HANDLE)(W32kRimSerial << 2);
}

static
PW32K_RIM
W32kFindRim(
    _In_opt_ HANDLE Handle)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();
    PW32K_RIM Rim;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLocked());

    if (Handle == NULL || W32Process == NULL)
        return NULL;
    for (Link = W32kRims.Flink; Link != &W32kRims; Link = Link->Flink)
    {
        Rim = CONTAINING_RECORD(Link, W32K_RIM, Link);
        if (Rim->Handle == Handle && Rim->Process == W32Process)
            return Rim;
    }
    return NULL;
}

static
PW32K_RIM_OBSERVER
W32kFindRimObserver(
    _In_opt_ HANDLE Handle)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();
    PW32K_RIM_OBSERVER Observer;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLocked());

    if (Handle == NULL || W32Process == NULL)
        return NULL;
    for (Link = W32kRimObservers.Flink; Link != &W32kRimObservers; Link = Link->Flink)
    {
        Observer = CONTAINING_RECORD(Link, W32K_RIM_OBSERVER, Link);
        if (Observer->Handle == Handle && Observer->Process == W32Process)
            return Observer;
    }
    return NULL;
}

static
VOID
W32kRimQueueChange(
    _Inout_ PW32K_RIM Rim,
    _In_ PW32K_RAW_DEVICE Device,
    _In_ DWORD Code)
{
    PW32K_RIM_CHANGE Change;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Rim->PnpEvent != NULL);

    Change = ExAllocatePoolZero(PagedPool, sizeof(*Change), W32K_TAG_RAW_DEVICE);
    if (Change == NULL)
        return;
    Change->Device = Device->Header.Handle;
    Change->Code = Code;
    /* FIXME: the RIM_DEVICE_TYPE values of the callback are not measured; the raw input device type stands in */
    Change->DeviceType = Device->Info.dwType;
    Change->InputType = W32kRimInputType(Device);
    W32kRimDeviceUsage(Device, &Change->Page, &Change->Usage);
    InsertTailList(&Rim->Changes, &Change->Link);
    KeSetEvent(Rim->PnpEvent, IO_NO_INCREMENT, FALSE);
    if (Rim->AsyncWork == NULL)
        return;
    /* The reader may release its own semaphore to its limit */
    _SEH2_TRY
    {
        KeReleaseSemaphore(Rim->AsyncWork, IO_NO_INCREMENT, 1, FALSE);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;
}

VOID
W32kRimDeviceChanged(
    _In_ PW32K_RAW_DEVICE Device,
    _In_ DWORD Code)
{
    PW32K_RIM Rim;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Code == RIM_DEVICE_CREATED || Code == RIM_DEVICE_DESTROYED);

    for (Link = W32kRims.Flink; Link != &W32kRims; Link = Link->Flink)
    {
        Rim = CONTAINING_RECORD(Link, W32K_RIM, Link);
        if (W32kRimCovers(Rim, Device))
            W32kRimQueueChange(Rim, Device, Code);
    }
}

static
VOID
W32kRimQueueFrame(
    _Inout_ PW32K_RIM Rim,
    _In_ PW32K_RAW_DEVICE Device,
    _In_reads_bytes_(Bytes) const VOID *Data,
    _In_ ULONG Bytes)
{
    PW32K_RIM_FRAME Frame;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Bytes != 0);

    if (Bytes > MAXULONG - FIELD_OFFSET(W32K_RIM_FRAME, Data))
        return;
    Frame = ExAllocatePoolZero(PagedPool, FIELD_OFFSET(W32K_RIM_FRAME, Data) + Bytes, W32K_TAG_RAW_DEVICE);
    if (Frame == NULL)
        return;
    Frame->Device = Device->Header.Handle;
    Frame->InputType = W32kRimInputType(Device);
    Frame->Bytes = Bytes;
    RtlCopyMemory(Frame->Data, Data, Bytes);
    if (Rim->FrameCount == W32K_RIM_MAX_FRAMES)
    {
        ASSERT(!IsListEmpty(&Rim->Frames));
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&Rim->Frames), W32K_RIM_FRAME, Link), W32K_TAG_RAW_DEVICE);
        Rim->FrameCount--;
    }
    InsertTailList(&Rim->Frames, &Frame->Link);
    Rim->FrameCount++;
    if (Rim->ReadEvent != NULL)
        KeSetEvent(Rim->ReadEvent, IO_NO_INCREMENT, FALSE);
}

/* The message an observer finds in its buffer: the read as the device returned it, right after the header */
static
VOID
W32kRimObserve(
    _Inout_ PW32K_RIM_OBSERVER Observer,
    _In_ PW32K_RAW_DEVICE Device,
    _In_reads_bytes_(Bytes) const VOID *Data,
    _In_ ULONG Bytes)
{
    RIMOBSERVERMESSAGE Message;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Observer->System != NULL);
    ASSERT(Observer->Size >= sizeof(Message));

    if (!Observer->Armed)
    {
        Observer->Dropped = TRUE;
        return;
    }
    RtlZeroMemory(&Message, sizeof(Message));
    /* FIXME: a WoW64 observer gets the 64-bit layout of the message */
    if (Bytes > Observer->Size - sizeof(Message))
    {
        Message.type = RIMMSG_ERR;
        Message.err.code = RIMERR_BUFFER_TOO_SMALL;
        Message.err.dwInformation = sizeof(Message) + Bytes;
    }
    else
    {
        Message.type = RIMMSG_DATA;
        Message.data.hRimDev = Device->Header.Handle;
        Message.data.iosb.Status = STATUS_SUCCESS;
        Message.data.iosb.Information = Bytes;
        Message.data.dwInputType = W32kRimInputType(Device);
        Message.data.pInputData = Observer->User + sizeof(Message);
        RtlCopyMemory(Observer->System + sizeof(Message), Data, Bytes);
    }
    RtlCopyMemory(Observer->System, &Message, sizeof(Message));
    Observer->Armed = FALSE;
    KeSetEvent(Observer->Ready, IO_NO_INCREMENT, FALSE);
}

/* The readers and observers of a device see each read; an observer that suppresses input keeps it from the system */
BOOLEAN
W32kRimDeviceInput(
    _In_ PW32K_RAW_DEVICE Device,
    _In_reads_bytes_(Bytes) const VOID *Data,
    _In_ ULONG Bytes)
{
    PW32K_RIM_OBSERVER Observer;
    BOOLEAN Suppressed = FALSE;
    PW32K_RIM Rim;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Bytes != 0);

    /* FIXME: a reader registered for a device does not take its input from the system as the raw input manager may */
    for (Link = W32kRims.Flink; Link != &W32kRims; Link = Link->Flink)
    {
        Rim = CONTAINING_RECORD(Link, W32K_RIM, Link);
        if (W32kRimCovers(Rim, Device))
            W32kRimQueueFrame(Rim, Device, Data, Bytes);
    }
    for (Link = W32kRimObservers.Flink; Link != &W32kRimObservers; Link = Link->Flink)
    {
        Observer = CONTAINING_RECORD(Link, W32K_RIM_OBSERVER, Link);
        if (!W32kRimObserverCovers(Observer, Device))
            continue;
        if (Observer->Flags & RIMOBSERVERFLAGS_OBSERVE_INPUT)
            W32kRimObserve(Observer, Device, Data, Bytes);
        if (Observer->Flags & RIMOBSERVERFLAGS_SUPPRESS_INPUT)
            Suppressed = TRUE;
    }
    return Suppressed;
}

static
VOID
W32kRimFreeChanges(
    _Inout_ PW32K_RIM Rim)
{
    while (!IsListEmpty(&Rim->Changes))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&Rim->Changes), W32K_RIM_CHANGE, Link), W32K_TAG_RAW_DEVICE);
}

static
VOID
W32kRimDestroy(
    _Inout_ PW32K_RIM Rim,
    _In_ BOOLEAN ProcessExit)
{
    PW32K_RIM_BUFFER Buffer;
    SIZE_T Size;

    ASSERT(W32kIsUserLockedExclusive());

    RemoveEntryList(&Rim->Link);
    W32kRimFreeChanges(Rim);
    while (!IsListEmpty(&Rim->Frames))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&Rim->Frames), W32K_RIM_FRAME, Link), W32K_TAG_RAW_DEVICE);
    Rim->FrameCount = 0;
    while (!IsListEmpty(&Rim->Buffers))
    {
        Buffer = CONTAINING_RECORD(RemoveHeadList(&Rim->Buffers), W32K_RIM_BUFFER, Link);
        if (!ProcessExit)
        {
            Size = 0;
            ZwFreeVirtualMemory(NtCurrentProcess(), &Buffer->Base, &Size, MEM_RELEASE);
        }
        ExFreePoolWithTag(Buffer, W32K_TAG_RAW_DEVICE);
    }
    if (Rim->ReadEvent != NULL)
        ObDereferenceObject(Rim->ReadEvent);
    if (Rim->PnpEvent != NULL)
        ObDereferenceObject(Rim->PnpEvent);
    if (Rim->Timer != NULL)
        ObDereferenceObject(Rim->Timer);
    if (Rim->AsyncWork != NULL)
        ObDereferenceObject(Rim->AsyncWork);
    if (Rim->Usages != NULL)
        ExFreePoolWithTag(Rim->Usages, W32K_TAG_RAW_DEVICE);
    if (Rim->DeviceName.Buffer != NULL)
        ExFreePoolWithTag(Rim->DeviceName.Buffer, W32K_TAG_RAW_DEVICE);
    ExFreePoolWithTag(Rim, W32K_TAG_RAW_DEVICE);
}

static
VOID
W32kRimUnmapObserver(
    _Inout_ PW32K_RIM_OBSERVER Observer)
{
    if (Observer->Mdl != NULL)
    {
        MmUnlockPages(Observer->Mdl);
        IoFreeMdl(Observer->Mdl);
    }
    Observer->Mdl = NULL;
    Observer->System = NULL;
    Observer->User = NULL;
    Observer->Size = 0;
}

static
VOID
W32kRimDestroyObserver(
    _Inout_ PW32K_RIM_OBSERVER Observer)
{
    ASSERT(W32kIsUserLockedExclusive());

    RemoveEntryList(&Observer->Link);
    W32kRimUnmapObserver(Observer);
    if (Observer->Ready != NULL)
        ObDereferenceObject(Observer->Ready);
    ExFreePoolWithTag(Observer, W32K_TAG_RAW_DEVICE);
}

VOID
W32kRimProcessExit(
    _In_ PW32K_PROCESS W32Process)
{
    PW32K_RIM_OBSERVER Observer;
    PW32K_RIM Rim;
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;

    ASSERT(W32kIsUserLockedExclusive());

    for (Link = W32kRims.Flink; Link != &W32kRims; Link = Next)
    {
        Next = Link->Flink;
        Rim = CONTAINING_RECORD(Link, W32K_RIM, Link);
        if (Rim->Process == W32Process)
            W32kRimDestroy(Rim, TRUE);
    }
    for (Link = W32kRimObservers.Flink; Link != &W32kRimObservers; Link = Next)
    {
        Next = Link->Flink;
        Observer = CONTAINING_RECORD(Link, W32K_RIM_OBSERVER, Link);
        if (Observer->Process == W32Process)
            W32kRimDestroyObserver(Observer);
    }
}

/* FIXME: the right to read or observe every input device is not measured; SeTcbPrivilege stands in */
static
BOOLEAN
W32kRimCallerTrusted(VOID)
{
    return SeSinglePrivilegeCheck(SeExports->SeTcbPrivilege, UserMode);
}

static
VOID
W32kRimQueueExisting(
    _In_ PW32K_RAW_DEVICE Device,
    _In_opt_ PVOID Context)
{
    PW32K_RIM Rim = Context;

    ASSERT(Rim != NULL);

    if (W32kRimCovers(Rim, Device))
        W32kRimQueueChange(Rim, Device, RIM_DEVICE_CREATED);
}

static
NTSTATUS
W32kRimCaptureName(
    _In_opt_ PUNICODE_STRING UserName,
    _Out_ PUNICODE_STRING Name)
{
    UNICODE_STRING Captured;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    RtlInitEmptyUnicodeString(Name, NULL, 0);
    if (UserName == NULL)
        return STATUS_SUCCESS;
    _SEH2_TRY
    {
        ProbeForRead(UserName, sizeof(*UserName), sizeof(ULONG));
        Captured = *UserName;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    if ((Captured.Length & 1) || Captured.Length > Captured.MaximumLength || (Captured.Length != 0 && Captured.Buffer == NULL))
        return STATUS_INVALID_PARAMETER;
    if (Captured.Length == 0)
        return STATUS_SUCCESS;
    Name->Buffer = ExAllocatePoolZero(PagedPool, Captured.Length + sizeof(WCHAR), W32K_TAG_RAW_DEVICE);
    if (Name->Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    _SEH2_TRY
    {
        ProbeForRead(Captured.Buffer, Captured.Length, sizeof(WCHAR));
        RtlCopyMemory(Name->Buffer, Captured.Buffer, Captured.Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Name->Buffer, W32K_TAG_RAW_DEVICE);
        RtlInitEmptyUnicodeString(Name, NULL, 0);
        return Status;
    }
    Name->Length = Captured.Length;
    Name->MaximumLength = Captured.Length + sizeof(WCHAR);
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kRimReferenceOptional(
    _In_opt_ HANDLE Handle,
    _In_ ACCESS_MASK Access,
    _In_opt_ POBJECT_TYPE Type,
    _Out_ PVOID *Object)
{
    NTSTATUS Status;

    PAGED_CODE();

    *Object = NULL;
    if (Handle == NULL)
        return STATUS_SUCCESS;
    Status = ObReferenceObjectByHandle(Handle, Access, Type, UserMode, Object, NULL);
    if (!NT_SUCCESS(Status))
        *Object = NULL;
    return Status;
}

NTSTATUS
APIENTRY
NtRIMRegisterForInputEx(
    _In_ DWORD InputTypes,
    _In_opt_ PUNICODE_STRING UserDeviceName,
    _In_opt_ DWORD UsageCount,
    _In_reads_opt_(UsageCount) const RIM_USAGE_AND_PAGE *UserUsages,
    _In_ HANDLE PnpEvent,
    _In_opt_ HANDLE Timer,
    _In_opt_ HANDLE AsyncWork,
    _In_opt_ PVOID Context,
    _In_opt_ RIMDEVCHANGECALLBACKPROC Callback,
    _Out_ PHANDLE UserHandle)
{
    PW32K_RIM Rim;
    HANDLE Handle;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (InputTypes == 0 || (InputTypes & ~RIM_INPUT_TYPE_ALL) || UsageCount > W32K_RIM_MAX_USAGES ||
        (UsageCount != 0 && UserUsages == NULL) || PnpEvent == NULL || UserHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    if (!W32kRimCallerTrusted())
        return STATUS_ACCESS_DENIED;
    Rim = ExAllocatePoolZero(PagedPool, sizeof(*Rim), W32K_TAG_RAW_DEVICE);
    if (Rim == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    InitializeListHead(&Rim->Link);
    InitializeListHead(&Rim->Changes);
    InitializeListHead(&Rim->Frames);
    InitializeListHead(&Rim->Buffers);
    Rim->InputTypes = InputTypes;
    Rim->Context = Context;
    Rim->Callback = (PVOID)Callback;
    if (UsageCount != 0)
    {
        Rim->Usages = ExAllocatePoolZero(PagedPool, UsageCount * sizeof(RIM_USAGE_AND_PAGE), W32K_TAG_RAW_DEVICE);
        if (Rim->Usages == NULL)
            Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    if (NT_SUCCESS(Status) && UsageCount != 0)
    {
        _SEH2_TRY
        {
            ProbeForRead((PVOID)UserUsages, UsageCount * sizeof(RIM_USAGE_AND_PAGE), sizeof(USHORT));
            RtlCopyMemory(Rim->Usages, UserUsages, UsageCount * sizeof(RIM_USAGE_AND_PAGE));
            Rim->UsageCount = UsageCount;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    if (NT_SUCCESS(Status))
        Status = W32kRimCaptureName(UserDeviceName, &Rim->DeviceName);
    if (NT_SUCCESS(Status))
        Status = W32kRimReferenceOptional(PnpEvent, EVENT_MODIFY_STATE, *ExEventObjectType, (PVOID *)&Rim->PnpEvent);
    /* TODO: the timer work of a reader: the timer is only kept */
    if (NT_SUCCESS(Status))
        Status = W32kRimReferenceOptional(Timer, 0, NULL, &Rim->Timer);
    if (NT_SUCCESS(Status))
        Status = W32kRimReferenceOptional(AsyncWork, SEMAPHORE_MODIFY_STATE, *ExSemaphoreObjectType,
                                          (PVOID *)&Rim->AsyncWork);
    if (!NT_SUCCESS(Status))
    {
        W32kEnterUserExclusive();
        InsertTailList(&W32kRims, &Rim->Link);
        W32kRimDestroy(Rim, FALSE);
        W32kLeaveUser();
        return Status;
    }

    W32kEnterUserExclusive();
    Rim->Process = W32kGetCurrentProcess();
    if (Rim->Process == NULL)
    {
        InsertTailList(&W32kRims, &Rim->Link);
        W32kRimDestroy(Rim, FALSE);
        W32kLeaveUser();
        return STATUS_ACCESS_DENIED;
    }
    Handle = W32kRimNewHandle();
    Rim->Handle = Handle;
    InsertTailList(&W32kRims, &Rim->Link);
    W32kForEachRawDevice(W32kRimQueueExisting, Rim);
    W32kLeaveUser();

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
    if (!NT_SUCCESS(Status))
    {
        W32kEnterUserExclusive();
        Rim = W32kFindRim(Handle);
        if (Rim != NULL)
            W32kRimDestroy(Rim, FALSE);
        W32kLeaveUser();
    }
    return Status;
}

NTSTATUS
APIENTRY
NtRIMUnregisterForInput(
    _In_ HANDLE Handle)
{
    PW32K_RIM Rim;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Rim = W32kFindRim(Handle);
    if (Rim != NULL)
        W32kRimDestroy(Rim, FALSE);
    W32kLeaveUser();
    return (Rim != NULL) ? STATUS_SUCCESS : STATUS_INVALID_HANDLE;
}

/* The reader learns of each device change through its callback, called from the thread that asks */
static
NTSTATUS
W32kRimDeliverChanges(
    _In_ HANDLE Handle)
{
    W32K_RIM_DEVICE_CHANGE_PARAMS Params;
    PW32K_RIM_CHANGE Change;
    PW32K_RIM Rim;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Rim = W32kFindRim(Handle);
    if (Rim == NULL)
    {
        W32kLeaveUser();
        return STATUS_INVALID_HANDLE;
    }
    while (Rim != NULL && !IsListEmpty(&Rim->Changes))
    {
        Change = CONTAINING_RECORD(RemoveHeadList(&Rim->Changes), W32K_RIM_CHANGE, Link);
        if (Rim->Callback == NULL)
        {
            ExFreePoolWithTag(Change, W32K_TAG_RAW_DEVICE);
            continue;
        }
        RtlZeroMemory(&Params, sizeof(Params));
        Params.Callback = (ULONG_PTR)Rim->Callback;
        Params.Rim = (ULONG_PTR)Rim->Handle;
        Params.Device = (ULONG_PTR)Change->Device;
        Params.Context = (ULONG_PTR)Rim->Context;
        /* FIXME: the device identity of the callback is not measured; 0 stands in */
        Params.Identity = 0;
        Params.Code = Change->Code;
        Params.DeviceType = Change->DeviceType;
        Params.InputType = Change->InputType;
        Params.Usage = Change->Usage;
        Params.UsagePage = Change->Page;
        ExFreePoolWithTag(Change, W32K_TAG_RAW_DEVICE);
        Status = W32kCallClient(W32kCallbackRimDeviceChange, &Params, sizeof(Params), NULL, NULL);
        ASSERT(W32kIsUserLockedExclusive());
        Rim = W32kFindRim(Handle);
        if (!NT_SUCCESS(Status))
            break;
    }
    if (Rim != NULL && IsListEmpty(&Rim->Changes))
        KeClearEvent(Rim->PnpEvent);
    W32kLeaveUser();
    return Status;
}

NTSTATUS
APIENTRY
NtRIMOnPnpNotification(
    _In_ HANDLE Handle)
{
    PAGED_CODE();

    return W32kRimDeliverChanges(Handle);
}

NTSTATUS
APIENTRY
NtRIMOnAsyncPnpWorkNotification(
    _In_ HANDLE Handle)
{
    PAGED_CODE();

    /* FIXME: the work an asynchronous device notification does apart from the change callbacks is not measured */
    return W32kRimDeliverChanges(Handle);
}

NTSTATUS
APIENTRY
NtRIMOnTimerNotification(
    _In_ HANDLE Handle)
{
    PW32K_RIM Rim;

    PAGED_CODE();

    W32kEnterUserShared();
    Rim = W32kFindRim(Handle);
    W32kLeaveUser();
    /* TODO: the timer work of a reader, such as key repeat; a timer notification changes nothing until it is written */
    return (Rim != NULL) ? STATUS_SUCCESS : STATUS_INVALID_HANDLE;
}

/* FIXME: the input layout a read returns is not measured: it is the read the device gave, as the raw input thread got it */
NTSTATUS
APIENTRY
NtRIMReadInput(
    _In_ HANDLE Handle,
    _Inout_ PVOID *UserBuffer,
    _In_ ULONG Length,
    _In_ HANDLE CompletionEvent,
    _Out_ PHANDLE UserDevice,
    _Out_ PDWORD UserInputType,
    _Inout_ PIO_STATUS_BLOCK UserIosb)
{
    PW32K_RIM_BUFFER Allocation = NULL;
    PW32K_RIM_FRAME Frame = NULL;
    PKEVENT Event = NULL;
    PKEVENT Previous = NULL;
    PW32K_RIM Rim;
    PVOID Buffer = NULL;
    ULONG_PTR ZeroBits;
    SIZE_T Size;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserBuffer == NULL || UserDevice == NULL || UserInputType == NULL || UserIosb == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = W32kRimReferenceOptional(CompletionEvent, EVENT_MODIFY_STATE, *ExEventObjectType, (PVOID *)&Event);
    if (!NT_SUCCESS(Status))
        return Status;
    _SEH2_TRY
    {
        ProbeForWrite(UserBuffer, sizeof(*UserBuffer), sizeof(ULONG));
        Buffer = *UserBuffer;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        if (Event != NULL)
            ObDereferenceObject(Event);
        return Status;
    }

    W32kEnterUserExclusive();
    Rim = W32kFindRim(Handle);
    if (Rim == NULL)
    {
        Status = STATUS_INVALID_HANDLE;
    }
    else if (IsListEmpty(&Rim->Frames))
    {
        Previous = Rim->ReadEvent;
        Rim->ReadEvent = Event;
        Event = NULL;
        if (Rim->ReadEvent != NULL)
            KeClearEvent(Rim->ReadEvent);
        Status = STATUS_PENDING;
    }
    else
    {
        Frame = CONTAINING_RECORD(Rim->Frames.Flink, W32K_RIM_FRAME, Link);
        if (Buffer != NULL && Length < Frame->Bytes)
        {
            Frame = NULL;
            Status = STATUS_BUFFER_TOO_SMALL;
        }
        else
        {
            RemoveEntryList(&Frame->Link);
            Rim->FrameCount--;
        }
    }
    W32kLeaveUser();
    if (Previous != NULL)
        ObDereferenceObject(Previous);
    if (Event != NULL)
        ObDereferenceObject(Event);
    if (Frame == NULL)
        return Status;

    if (Buffer == NULL)
    {
        /* A 32-bit reader gets the buffer at an address its pointers can hold */
        ZeroBits = (PsGetProcessWow64Process(PsGetCurrentProcess()) != NULL) ? MAXLONG : 0;
        Allocation = ExAllocatePoolZero(PagedPool, sizeof(*Allocation), W32K_TAG_RAW_DEVICE);
        Size = max(Frame->Bytes, Length);
        Status = (Allocation != NULL) ? ZwAllocateVirtualMemory(NtCurrentProcess(), &Buffer, ZeroBits, &Size,
                                                                MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)
                                      : STATUS_INSUFFICIENT_RESOURCES;
    }
    if (NT_SUCCESS(Status))
    {
        _SEH2_TRY
        {
            ProbeForWrite(Buffer, Frame->Bytes, sizeof(UCHAR));
            RtlCopyMemory(Buffer, Frame->Data, Frame->Bytes);
            *UserBuffer = Buffer;
            ProbeForWrite(UserDevice, sizeof(*UserDevice), sizeof(ULONG));
            *UserDevice = Frame->Device;
            ProbeForWrite(UserInputType, sizeof(*UserInputType), sizeof(ULONG));
            *UserInputType = Frame->InputType;
            ProbeForWrite(UserIosb, sizeof(*UserIosb), sizeof(ULONG));
            UserIosb->Status = STATUS_SUCCESS;
            UserIosb->Information = Frame->Bytes;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    ExFreePoolWithTag(Frame, W32K_TAG_RAW_DEVICE);
    if (Allocation == NULL)
        return Status;
    if (NT_SUCCESS(Status))
    {
        Allocation->Base = Buffer;
        W32kEnterUserExclusive();
        Rim = W32kFindRim(Handle);
        if (Rim != NULL)
        {
            InsertTailList(&Rim->Buffers, &Allocation->Link);
            Allocation = NULL;
        }
        W32kLeaveUser();
    }
    else if (Buffer != NULL)
    {
        Size = 0;
        ZwFreeVirtualMemory(NtCurrentProcess(), &Buffer, &Size, MEM_RELEASE);
    }
    if (Allocation != NULL)
        ExFreePoolWithTag(Allocation, W32K_TAG_RAW_DEVICE);
    return Status;
}

NTSTATUS
APIENTRY
NtRIMFreeInputBuffer(
    _In_ HANDLE Handle,
    _In_ PVOID Base)
{
    PW32K_RIM_BUFFER Buffer = NULL;
    PW32K_RIM Rim;
    PLIST_ENTRY Link;
    SIZE_T Size = 0;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Rim = W32kFindRim(Handle);
    for (Link = (Rim != NULL) ? Rim->Buffers.Flink : NULL; Link != NULL && Link != &Rim->Buffers; Link = Link->Flink)
    {
        if (CONTAINING_RECORD(Link, W32K_RIM_BUFFER, Link)->Base != Base)
            continue;
        Buffer = CONTAINING_RECORD(Link, W32K_RIM_BUFFER, Link);
        RemoveEntryList(&Buffer->Link);
        break;
    }
    W32kLeaveUser();
    if (Rim == NULL)
        return STATUS_INVALID_HANDLE;
    if (Buffer == NULL)
        return STATUS_INVALID_PARAMETER;
    ZwFreeVirtualMemory(NtCurrentProcess(), &Buffer->Base, &Size, MEM_RELEASE);
    ExFreePoolWithTag(Buffer, W32K_TAG_RAW_DEVICE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kRimMapObserver(
    _Inout_ PW32K_RIM_OBSERVER Observer,
    _In_ PVOID User,
    _In_ ULONG Size)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PMDL Mdl;

    PAGED_CODE();

    if (User == NULL || Size < sizeof(RIMOBSERVERMESSAGE) || Size > W32K_RIM_MAX_OBSERVER_BUFFER)
        return STATUS_INVALID_PARAMETER;
    Mdl = IoAllocateMdl(User, Size, FALSE, FALSE, NULL);
    if (Mdl == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    _SEH2_TRY
    {
        ProbeForWrite(User, Size, sizeof(ULONG));
        MmProbeAndLockPages(Mdl, UserMode, IoWriteAccess);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        IoFreeMdl(Mdl);
        return Status;
    }
    Observer->System = MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority | MdlMappingNoExecute);
    if (Observer->System == NULL)
    {
        MmUnlockPages(Mdl);
        IoFreeMdl(Mdl);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Observer->Mdl = Mdl;
    Observer->User = User;
    Observer->Size = Size;
    return STATUS_SUCCESS;
}

NTSTATUS
APIENTRY
NtRIMAddInputObserver(
    _In_reads_bytes_(Size) PVOID UserBuffer,
    _In_ DWORD Size,
    _In_ HANDLE ReadyEvent,
    _In_ DWORD InputType,
    _In_ DWORD Page,
    _In_ DWORD Usage,
    _In_ DWORD Flags,
    _Out_ PHANDLE UserHandle)
{
    PW32K_RIM_OBSERVER Observer;
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();

    if (InputType == 0 || (InputType & ~RIM_INPUT_TYPE_ALL) ||
        (Flags & ~(RIMOBSERVERFLAGS_OBSERVE_INPUT | RIMOBSERVERFLAGS_SUPPRESS_INPUT)) || Page > MAXUSHORT ||
        Usage > MAXUSHORT || ReadyEvent == NULL || UserHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    if (!W32kRimCallerTrusted())
        return STATUS_ACCESS_DENIED;
    Observer = ExAllocatePoolZero(PagedPool, sizeof(*Observer), W32K_TAG_RAW_DEVICE);
    if (Observer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    InitializeListHead(&Observer->Link);
    Observer->InputType = InputType;
    Observer->Page = Page;
    Observer->Usage = Usage;
    Observer->Flags = Flags;
    Status = W32kRimReferenceOptional(ReadyEvent, EVENT_MODIFY_STATE, *ExEventObjectType, (PVOID *)&Observer->Ready);
    if (NT_SUCCESS(Status))
        Status = W32kRimMapObserver(Observer, UserBuffer, Size);
    W32kEnterUserExclusive();
    InsertTailList(&W32kRimObservers, &Observer->Link);
    if (!NT_SUCCESS(Status))
    {
        W32kRimDestroyObserver(Observer);
        W32kLeaveUser();
        return Status;
    }
    Observer->Process = W32kGetCurrentProcess();
    if (Observer->Process == NULL)
    {
        W32kRimDestroyObserver(Observer);
        W32kLeaveUser();
        return STATUS_ACCESS_DENIED;
    }
    Handle = W32kRimNewHandle();
    Observer->Handle = Handle;
    W32kLeaveUser();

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
    if (!NT_SUCCESS(Status))
    {
        W32kEnterUserExclusive();
        Observer = W32kFindRimObserver(Handle);
        if (Observer != NULL)
            W32kRimDestroyObserver(Observer);
        W32kLeaveUser();
    }
    return Status;
}

NTSTATUS
APIENTRY
NtRIMUpdateInputObserverRegistration(
    _In_ HANDLE Handle,
    _In_ DWORD Flags,
    _In_reads_bytes_opt_(Size) PVOID UserBuffer,
    _In_opt_ DWORD Size)
{
    W32K_RIM_OBSERVER Mapping;
    PW32K_RIM_OBSERVER Observer;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (Flags & ~(RIMOBSERVERFLAGS_OBSERVE_INPUT | RIMOBSERVERFLAGS_SUPPRESS_INPUT))
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(&Mapping, sizeof(Mapping));
    if (UserBuffer != NULL)
    {
        Status = W32kRimMapObserver(&Mapping, UserBuffer, Size);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    W32kEnterUserExclusive();
    Observer = W32kFindRimObserver(Handle);
    if (Observer == NULL)
    {
        Status = STATUS_INVALID_HANDLE;
    }
    else
    {
        Observer->Flags = Flags;
        if (Mapping.Mdl != NULL)
        {
            W32kRimUnmapObserver(Observer);
            Observer->Mdl = Mapping.Mdl;
            Observer->System = Mapping.System;
            Observer->User = Mapping.User;
            Observer->Size = Mapping.Size;
            Mapping.Mdl = NULL;
        }
    }
    W32kLeaveUser();
    if (Mapping.Mdl != NULL)
        W32kRimUnmapObserver(&Mapping);
    return Status;
}

NTSTATUS
APIENTRY
NtRIMRemoveInputObserver(
    _In_ HANDLE Handle)
{
    PW32K_RIM_OBSERVER Observer;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Observer = W32kFindRimObserver(Handle);
    if (Observer != NULL)
        W32kRimDestroyObserver(Observer);
    W32kLeaveUser();
    return (Observer != NULL) ? STATUS_SUCCESS : STATUS_INVALID_HANDLE;
}

/* The observer takes the next read; one it missed while it was not waiting is reported first */
NTSTATUS
APIENTRY
NtRIMObserveNextInput(
    _In_ HANDLE Handle)
{
    PW32K_RIM_OBSERVER Observer;
    RIMOBSERVERMESSAGE Message;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Observer = W32kFindRimObserver(Handle);
    if (Observer != NULL && Observer->Dropped)
    {
        RtlZeroMemory(&Message, sizeof(Message));
        Message.type = RIMMSG_ERR;
        Message.err.code = RIMERR_DROPPED_INPUT;
        RtlCopyMemory(Observer->System, &Message, sizeof(Message));
        Observer->Dropped = FALSE;
        Observer->Armed = FALSE;
        KeSetEvent(Observer->Ready, IO_NO_INCREMENT, FALSE);
    }
    else if (Observer != NULL)
    {
        Observer->Armed = TRUE;
        KeClearEvent(Observer->Ready);
    }
    W32kLeaveUser();
    return (Observer != NULL) ? STATUS_SUCCESS : STATUS_INVALID_HANDLE;
}

/* A device of the reader's registration, or any device when the call takes no registration */
static
PW32K_RAW_DEVICE
W32kRimValidateDevice(
    _In_opt_ HANDLE RimHandle,
    _In_ BOOLEAN NeedRim,
    _In_opt_ HANDLE DeviceHandle,
    _Out_ PNTSTATUS Status)
{
    PW32K_RAW_DEVICE Device;
    PW32K_RIM Rim = NULL;

    ASSERT(W32kIsUserLocked());

    if (NeedRim)
    {
        Rim = W32kFindRim(RimHandle);
        if (Rim == NULL)
        {
            *Status = STATUS_INVALID_HANDLE;
            return NULL;
        }
    }
    Device = W32kValidateUserHandle(DeviceHandle, W32kUserRawDevice);
    if (Device == NULL)
    {
        *Status = STATUS_INVALID_HANDLE;
        return NULL;
    }
    *Status = STATUS_SUCCESS;
    return Device;
}

static
NTSTATUS
W32kRimPreparsedData(
    _In_opt_ HANDLE RimHandle,
    _In_ BOOLEAN NeedRim,
    _In_ HANDLE DeviceHandle,
    _Out_writes_bytes_opt_(*UserSize) PVOID UserBuffer,
    _Inout_ PDWORD UserSize)
{
    PW32K_RAW_DEVICE Device;
    PVOID Copy = NULL;
    DWORD Capacity = 0;
    DWORD Needed = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserSize == NULL)
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        ProbeForWrite(UserSize, sizeof(*UserSize), sizeof(ULONG));
        Capacity = *UserSize;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;

    W32kEnterUserShared();
    Device = W32kRimValidateDevice(RimHandle, NeedRim, DeviceHandle, &Status);
    if (Device != NULL && Device->Preparsed == NULL)
        Status = STATUS_NOT_SUPPORTED;
    if (Device != NULL && NT_SUCCESS(Status))
    {
        Needed = Device->PreparsedSize;
        if (UserBuffer != NULL && Capacity >= Needed)
        {
            Copy = ExAllocatePoolZero(PagedPool, Needed, W32K_TAG_RAW_DEVICE);
            if (Copy != NULL)
                RtlCopyMemory(Copy, Device->Preparsed, Needed);
            else
                Status = STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
        return Status;

    _SEH2_TRY
    {
        *UserSize = Needed;
        if (Copy != NULL)
        {
            ProbeForWrite(UserBuffer, Needed, sizeof(UCHAR));
            RtlCopyMemory(UserBuffer, Copy, Needed);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (Copy != NULL)
        ExFreePoolWithTag(Copy, W32K_TAG_RAW_DEVICE);
    if (NT_SUCCESS(Status) && Copy == NULL)
        Status = STATUS_BUFFER_TOO_SMALL;
    return Status;
}

NTSTATUS
APIENTRY
NtRIMGetDevicePreparsedData(
    _In_ HANDLE RimHandle,
    _In_ HANDLE DeviceHandle,
    _Out_writes_bytes_opt_(*Size) PVOID Buffer,
    _Inout_ PDWORD Size)
{
    PAGED_CODE();

    return W32kRimPreparsedData(RimHandle, TRUE, DeviceHandle, Buffer, Size);
}

NTSTATUS
APIENTRY
NtRIMGetDevicePreparsedDataLockfree(
    _In_ HANDLE DeviceHandle,
    _Out_writes_bytes_opt_(*Size) PVOID Buffer,
    _Inout_ PDWORD Size)
{
    PAGED_CODE();

    return W32kRimPreparsedData(NULL, FALSE, DeviceHandle, Buffer, Size);
}

/* The device instance of the device the reader opened, for RIM_DEVICE_PROP_PNP_INSTANCE_PATH */
static
NTSTATUS
W32kRimInstancePath(
    _In_opt_ PFILE_OBJECT File,
    _Out_ PWSTR *Path,
    _Out_ PULONG Size)
{
    PDEVICE_OBJECT Pdo;
    DEVPROPTYPE Type;
    NTSTATUS Status;

    PAGED_CODE();

    *Path = NULL;
    *Size = 0;
    if (File == NULL)
        return STATUS_NOT_SUPPORTED;
    Pdo = IoGetDeviceAttachmentBaseRef(File->DeviceObject);
    if (Pdo == NULL)
        return STATUS_NOT_SUPPORTED;
    Status = IoGetDevicePropertyData(Pdo, &DEVPKEY_Device_InstanceId, LOCALE_NEUTRAL, 0, 0, NULL, Size, &Type);
    if (Status == STATUS_BUFFER_TOO_SMALL && Type == DEVPROP_TYPE_STRING && *Size != 0)
    {
        *Path = ExAllocatePoolZero(PagedPool, *Size, W32K_TAG_RAW_DEVICE);
        Status = (*Path != NULL) ? IoGetDevicePropertyData(Pdo, &DEVPKEY_Device_InstanceId, LOCALE_NEUTRAL, 0, *Size,
                                                           *Path, Size, &Type)
                                 : STATUS_INSUFFICIENT_RESOURCES;
        if (!NT_SUCCESS(Status) && *Path != NULL)
        {
            ExFreePoolWithTag(*Path, W32K_TAG_RAW_DEVICE);
            *Path = NULL;
        }
    }
    else if (NT_SUCCESS(Status))
    {
        Status = STATUS_NOT_SUPPORTED;
    }
    ObDereferenceObject(Pdo);
    return Status;
}

static
NTSTATUS
W32kRimDeviceProperties(
    _In_opt_ HANDLE RimHandle,
    _In_ BOOLEAN NeedRim,
    _In_ HANDLE DeviceHandle,
    _Inout_ PRIMDEVICEPROPERTIES UserProperties)
{
    RIMDEVICEPROPERTIES Properties;
    PW32K_RAW_DEVICE Device;
    PFILE_OBJECT File = NULL;
    PWSTR Path = NULL;
    ULONG PathSize = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserProperties == NULL)
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        ProbeForWrite(UserProperties, sizeof(*UserProperties), sizeof(ULONG));
        Properties = *UserProperties;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;

    /* FIXME: the status of a property the device does not have is not measured */
    W32kEnterUserShared();
    Device = W32kRimValidateDevice(RimHandle, NeedRim, DeviceHandle, &Status);
    if (Device != NULL)
    {
        switch (Properties.dwDevicePropType)
        {
            case RIM_DEVICE_PROP_KEYBOARD:
                if (Device->Info.dwType != RIM_TYPEKEYBOARD)
                {
                    Status = STATUS_INVALID_PARAMETER;
                    break;
                }
                RtlZeroMemory(&Properties.keyboard, sizeof(Properties.keyboard));
                Properties.keyboard.KeyboardIdentifier.Type = Device->Attributes.Keyboard.KeyboardIdentifier.Type;
                Properties.keyboard.KeyboardIdentifier.Subtype = Device->Attributes.Keyboard.KeyboardIdentifier.Subtype;
                Properties.keyboard.KeyboardMode = Device->Attributes.Keyboard.KeyboardMode;
                Properties.keyboard.NumberOfFunctionKeys = Device->Attributes.Keyboard.NumberOfFunctionKeys;
                Properties.keyboard.NumberOfIndicators = Device->Attributes.Keyboard.NumberOfIndicators;
                Properties.keyboard.NumberOfKeysTotal = Device->Attributes.Keyboard.NumberOfKeysTotal;
                Properties.keyboard.InputDataQueueLength = Device->Attributes.Keyboard.InputDataQueueLength;
                Properties.keyboard.KeyRepeatMinimum.UnitId = Device->Attributes.Keyboard.KeyRepeatMinimum.UnitId;
                Properties.keyboard.KeyRepeatMinimum.Rate = Device->Attributes.Keyboard.KeyRepeatMinimum.Rate;
                Properties.keyboard.KeyRepeatMinimum.Delay = Device->Attributes.Keyboard.KeyRepeatMinimum.Delay;
                Properties.keyboard.KeyRepeatMaximum.UnitId = Device->Attributes.Keyboard.KeyRepeatMaximum.UnitId;
                Properties.keyboard.KeyRepeatMaximum.Rate = Device->Attributes.Keyboard.KeyRepeatMaximum.Rate;
                Properties.keyboard.KeyRepeatMaximum.Delay = Device->Attributes.Keyboard.KeyRepeatMaximum.Delay;
                break;
            case RIM_DEVICE_PROP_MOUSE:
                if (Device->Info.dwType != RIM_TYPEMOUSE)
                {
                    Status = STATUS_INVALID_PARAMETER;
                    break;
                }
                RtlZeroMemory(&Properties.mouse, sizeof(Properties.mouse));
                Properties.mouse.MouseIdentifier = Device->Attributes.Mouse.MouseIdentifier;
                Properties.mouse.NumberOfButtons = Device->Attributes.Mouse.NumberOfButtons;
                Properties.mouse.SampleRate = Device->Attributes.Mouse.SampleRate;
                Properties.mouse.InputDataQueueLength = Device->Attributes.Mouse.InputDataQueueLength;
                break;
            case RIM_DEVICE_PROP_HID:
                if (Device->Info.dwType != RIM_TYPEHID)
                {
                    Status = STATUS_INVALID_PARAMETER;
                    break;
                }
                RtlZeroMemory(&Properties.hid, sizeof(Properties.hid));
                Properties.hid.VendorID = (USHORT)Device->Info.hid.dwVendorId;
                Properties.hid.ProductID = (USHORT)Device->Info.hid.dwProductId;
                Properties.hid.VersionNumber = (USHORT)Device->Info.hid.dwVersionNumber;
                /* TODO: the adapter and target of the display a digitizer is mapped to */
                break;
            case RIM_DEVICE_PROP_PNP_INSTANCE_PATH:
                File = Device->File;
                if (File != NULL)
                    ObReferenceObject(File);
                break;
            case RIM_DEVICE_PROP_POINTER:
                /* TODO: the pointer device of a digitizer collection once digitizers become pointer input */
                Properties.pointer.PointerDevice = NULL;
                break;
            case RIM_DEVICE_PROP_DEVICE:
                Properties.device.IsInjectionDevice = (Device->Injector != NULL);
                break;
            default:
                Status = STATUS_INVALID_PARAMETER;
                break;
        }
    }
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
        return Status;

    if (Properties.dwDevicePropType == RIM_DEVICE_PROP_PNP_INSTANCE_PATH)
    {
        Status = W32kRimInstancePath(File, &Path, &PathSize);
        if (File != NULL)
            ObDereferenceObject(File);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    _SEH2_TRY
    {
        if (Path != NULL)
        {
            if (Properties.pnpInstancePath.cbBufferSize < PathSize || Properties.pnpInstancePath.pData == NULL)
            {
                Status = STATUS_BUFFER_TOO_SMALL;
            }
            else
            {
                ProbeForWrite(Properties.pnpInstancePath.pData, PathSize, sizeof(WCHAR));
                RtlCopyMemory(Properties.pnpInstancePath.pData, Path, PathSize);
            }
            Properties.pnpInstancePath.cbBufferSize = PathSize;
        }
        *UserProperties = Properties;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (Path != NULL)
        ExFreePoolWithTag(Path, W32K_TAG_RAW_DEVICE);
    return Status;
}

NTSTATUS
APIENTRY
NtRIMGetDeviceProperties(
    _In_ HANDLE RimHandle,
    _In_ HANDLE DeviceHandle,
    _Inout_ PRIMDEVICEPROPERTIES Properties)
{
    PAGED_CODE();

    return W32kRimDeviceProperties(RimHandle, TRUE, DeviceHandle, Properties);
}

NTSTATUS
APIENTRY
NtRIMGetDevicePropertiesLockfree(
    _In_ HANDLE DeviceHandle,
    _Inout_ PRIMDEVICEPROPERTIES Properties)
{
    PAGED_CODE();

    return W32kRimDeviceProperties(NULL, FALSE, DeviceHandle, Properties);
}

/* Two collections are siblings when they come from one physical device: the same parent device instance */
NTSTATUS
APIENTRY
NtRIMAreSiblingDevices(
    _In_ HANDLE First,
    _In_ HANDLE Second,
    _Out_ PBOOL UserSiblings)
{
    PW32K_RAW_DEVICE One;
    PW32K_RAW_DEVICE Two;
    BOOL Siblings = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserSiblings == NULL)
        return STATUS_INVALID_PARAMETER;
    W32kEnterUserShared();
    One = W32kValidateUserHandle(First, W32kUserRawDevice);
    Two = W32kValidateUserHandle(Second, W32kUserRawDevice);
    if (One == NULL || Two == NULL)
        Status = STATUS_INVALID_HANDLE;
    else if (One->Injection != NULL || Two->Injection != NULL)
        Siblings = One->Injection != NULL && Two->Injection != NULL && One->Injection->Parent != NULL &&
                   One->Injection->Parent == Two->Injection->Parent;
    else
        Siblings = One->Parent.Length != 0 && RtlEqualUnicodeString(&One->Parent, &Two->Parent, TRUE);
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
        return Status;
    _SEH2_TRY
    {
        ProbeForWrite(UserSiblings, sizeof(*UserSiblings), sizeof(ULONG));
        *UserSiblings = Siblings;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* A device control to a device of the reader's registration, sent to the device the raw input thread opened */
NTSTATUS
APIENTRY
NtRIMDeviceIoControl(
    _In_ HANDLE RimHandle,
    _In_ HANDLE DeviceHandle,
    _In_ DWORD Code,
    _In_reads_bytes_opt_(InputLength) PVOID UserInput,
    _In_ DWORD InputLength,
    _Out_writes_bytes_opt_(OutputLength) PVOID UserOutput,
    _In_ DWORD OutputLength,
    _Out_ LPDWORD UserReturned,
    _In_ BOOL Internal)
{
    PIO_STACK_LOCATION Stack;
    PW32K_RAW_DEVICE Device;
    PFILE_OBJECT File = NULL;
    IO_STATUS_BLOCK Iosb;
    PVOID Buffer = NULL;
    KEVENT Event;
    PIRP Irp;
    DWORD Returned = 0;
    ULONG Length;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (InputLength > W32K_RIM_MAX_CONTROL_BUFFER || OutputLength > W32K_RIM_MAX_CONTROL_BUFFER ||
        (InputLength != 0 && UserInput == NULL) || (OutputLength != 0 && UserOutput == NULL) || UserReturned == NULL)
        return STATUS_INVALID_PARAMETER;
    if (!W32kRimCallerTrusted())
        return STATUS_ACCESS_DENIED;
    W32kEnterUserShared();
    Device = W32kRimValidateDevice(RimHandle, TRUE, DeviceHandle, &Status);
    if (Device != NULL && Device->File == NULL)
        Status = STATUS_NOT_SUPPORTED;
    if (Device != NULL && NT_SUCCESS(Status))
    {
        File = Device->File;
        ObReferenceObject(File);
    }
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
        return Status;

    Length = max(InputLength, OutputLength);
    if (Length != 0)
    {
        Buffer = ExAllocatePoolZero(NonPagedPoolNx, Length, W32K_TAG_RAW_DEVICE);
        if (Buffer == NULL)
            Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    if (NT_SUCCESS(Status) && InputLength != 0)
    {
        _SEH2_TRY
        {
            ProbeForRead(UserInput, InputLength, sizeof(UCHAR));
            RtlCopyMemory(Buffer, UserInput, InputLength);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    if (NT_SUCCESS(Status))
    {
        KeInitializeEvent(&Event, NotificationEvent, FALSE);
        Irp = IoBuildDeviceIoControlRequest(Code, IoGetRelatedDeviceObject(File), Buffer, InputLength, Buffer,
                                            OutputLength, Internal ? TRUE : FALSE, &Event, &Iosb);
        if (Irp == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        else
        {
            Stack = IoGetNextIrpStackLocation(Irp);
            Stack->FileObject = File;
            Status = IoCallDriver(IoGetRelatedDeviceObject(File), Irp);
            if (Status == STATUS_PENDING)
            {
                KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
                Status = Iosb.Status;
            }
            if (NT_SUCCESS(Status))
                Returned = (DWORD)min(Iosb.Information, (ULONG_PTR)OutputLength);
        }
    }
    ObDereferenceObject(File);
    if (NT_SUCCESS(Status))
    {
        _SEH2_TRY
        {
            if (Returned != 0)
            {
                ProbeForWrite(UserOutput, Returned, sizeof(UCHAR));
                RtlCopyMemory(UserOutput, Buffer, Returned);
            }
            ProbeForWrite(UserReturned, sizeof(*UserReturned), sizeof(ULONG));
            *UserReturned = Returned;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    if (Buffer != NULL)
        ExFreePoolWithTag(Buffer, W32K_TAG_RAW_DEVICE);
    return Status;
}

NTSTATUS
APIENTRY
NtRIMEnableMonitorMappingForDevice(
    _In_ HANDLE RimHandle,
    _In_ HANDLE DeviceHandle,
    _Out_opt_ HMONITOR *UserMonitor)
{
    PW32K_RAW_DEVICE Device;
    NTSTATUS Status;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Device = W32kRimValidateDevice(RimHandle, TRUE, DeviceHandle, &Status);
    if (Device != NULL)
        Device->MonitorMapped = TRUE;
    W32kLeaveUser();
    if (!NT_SUCCESS(Status) || UserMonitor == NULL)
        return Status;
    _SEH2_TRY
    {
        ProbeForWrite(UserMonitor, sizeof(*UserMonitor), sizeof(ULONG));
        /* TODO: the monitor a digitizer is mapped to; no device has a mapping yet */
        *UserMonitor = NULL;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* FIXME: the units of the physical rectangle are not measured: the physical extents of the X and Y usages as the descriptor gives them */
NTSTATUS
APIENTRY
NtRIMGetPhysicalDeviceRect(
    _In_ HANDLE RimHandle,
    _In_ HANDLE DeviceHandle,
    _Out_ RECT *UserRect)
{
    HIDP_VALUE_CAPS X;
    HIDP_VALUE_CAPS Y;
    PW32K_RAW_DEVICE Device;
    USHORT Count;
    RECT Rect;
    NTSTATUS Status;

    PAGED_CODE();

    if (UserRect == NULL)
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(&Rect, sizeof(Rect));
    W32kEnterUserShared();
    Device = W32kRimValidateDevice(RimHandle, TRUE, DeviceHandle, &Status);
    if (Device != NULL && Device->Preparsed == NULL)
        Status = STATUS_NOT_SUPPORTED;
    if (Device != NULL && NT_SUCCESS(Status))
    {
        Count = 1;
        Status = HidP_GetSpecificValueCaps(HidP_Input, HID_USAGE_PAGE_GENERIC, 0, HID_USAGE_GENERIC_X, &X, &Count,
                                           Device->Preparsed);
        if (NT_SUCCESS(Status) && Count != 0)
        {
            Count = 1;
            Status = HidP_GetSpecificValueCaps(HidP_Input, HID_USAGE_PAGE_GENERIC, 0, HID_USAGE_GENERIC_Y, &Y, &Count,
                                               Device->Preparsed);
        }
        if (!NT_SUCCESS(Status) || Count == 0)
        {
            Status = STATUS_NOT_SUPPORTED;
        }
        else
        {
            Status = STATUS_SUCCESS;
            Rect.left = X.PhysicalMin;
            Rect.top = Y.PhysicalMin;
            Rect.right = X.PhysicalMax;
            Rect.bottom = Y.PhysicalMax;
        }
    }
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
        return Status;
    _SEH2_TRY
    {
        ProbeForWrite(UserRect, sizeof(*UserRect), sizeof(ULONG));
        *UserRect = Rect;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* The process that injects a device's input; 0 for a physical device */
NTSTATUS
APIENTRY
NtRIMGetSourceProcessId(
    _In_ HANDLE RimHandle,
    _In_ HANDLE DeviceHandle,
    _Out_ PDWORD UserProcessId)
{
    PW32K_RAW_DEVICE Device;
    DWORD ProcessId = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (UserProcessId == NULL)
        return STATUS_INVALID_PARAMETER;
    W32kEnterUserShared();
    Device = W32kRimValidateDevice(RimHandle, TRUE, DeviceHandle, &Status);
    if (Device != NULL && Device->Injector != NULL)
        ProcessId = HandleToUlong(PsGetProcessId(Device->Injector->Process));
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
        return Status;
    _SEH2_TRY
    {
        ProbeForWrite(UserProcessId, sizeof(*UserProcessId), sizeof(ULONG));
        *UserProcessId = ProcessId;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

NTSTATUS
APIENTRY
NtRIMQueryDevicePath(
    _In_ PUNICODE_STRING UserPath,
    _Out_ PHANDLE UserDevice)
{
    PW32K_RAW_DEVICE Device;
    UNICODE_STRING Path;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    if (UserPath == NULL || UserDevice == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = W32kRimCaptureName(UserPath, &Path);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Path.Length == 0)
        return STATUS_INVALID_PARAMETER;
    W32kEnterUserShared();
    Device = W32kFindRawDeviceByName(&Path);
    if (Device != NULL)
        Handle = Device->Header.Handle;
    W32kLeaveUser();
    ExFreePoolWithTag(Path.Buffer, W32K_TAG_RAW_DEVICE);
    if (Handle == NULL)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    _SEH2_TRY
    {
        ProbeForWrite(UserDevice, sizeof(*UserDevice), sizeof(ULONG));
        *UserDevice = Handle;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* FIXME: what an extended device property changes is not measured; the device only keeps the last one */
NTSTATUS
APIENTRY
NtRIMSetExtendedDeviceProperty(
    _In_ HANDLE DeviceHandle,
    _In_reads_bytes_(Size) PVOID UserProperty,
    _In_ DWORD Size)
{
    PW32K_RAW_DEVICE Device;
    PVOID Previous = NULL;
    PVOID Copy;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserProperty == NULL || Size == 0 || Size > W32K_RIM_MAX_PROPERTY)
        return STATUS_INVALID_PARAMETER;
    Copy = ExAllocatePoolZero(PagedPool, Size, W32K_TAG_RAW_DEVICE);
    if (Copy == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    _SEH2_TRY
    {
        ProbeForRead(UserProperty, Size, sizeof(UCHAR));
        RtlCopyMemory(Copy, UserProperty, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Copy, W32K_TAG_RAW_DEVICE);
        return Status;
    }
    W32kEnterUserExclusive();
    Device = W32kValidateUserHandle(DeviceHandle, W32kUserRawDevice);
    if (Device != NULL)
    {
        Previous = Device->ExtendedProperty;
        Device->ExtendedProperty = Copy;
        Device->ExtendedPropertySize = Size;
        Copy = NULL;
    }
    W32kLeaveUser();
    if (Previous != NULL)
        ExFreePoolWithTag(Previous, W32K_TAG_RAW_DEVICE);
    if (Copy != NULL)
        ExFreePoolWithTag(Copy, W32K_TAG_RAW_DEVICE);
    return (Device != NULL) ? STATUS_SUCCESS : STATUS_INVALID_HANDLE;
}

/* FIXME: what the deadzone rotation turns is not measured; the session only keeps the last value */
NTSTATUS
APIENTRY
NtRIMSetDeadzoneRotation(
    _In_ ULONG Rotation)
{
    PAGED_CODE();

    if (!W32kRimCallerTrusted())
        return STATUS_ACCESS_DENIED;
    W32kEnterUserExclusive();
    W32kRimDeadzoneRotation = Rotation;
    W32kLeaveUser();
    return STATUS_SUCCESS;
}

/* FIXME: what the test mode of the raw input manager changes is not measured; the session only keeps it */
NTSTATUS
APIENTRY
NtRIMSetTestModeStatus(
    _In_ BOOL TestMode)
{
    PAGED_CODE();

    if (!W32kRimCallerTrusted())
        return STATUS_ACCESS_DENIED;
    W32kEnterUserExclusive();
    W32kRimTestMode = (TestMode != FALSE);
    W32kLeaveUser();
    return STATUS_SUCCESS;
}
