/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Named events a driver shares with user mode
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#define NDEBUG
#include <debug.h>

/* PRIVATE FUNCTIONS **********************************************************/

NTSTATUS
IopCreateEvent(
    _In_ PUNICODE_STRING EventName,
    _Out_ PHANDLE EventHandle,
    _In_ BOOLEAN ManualReset)
{
    OBJECT_ATTRIBUTES ObjectAttributes;

    PAGED_CODE();

    InitializeObjectAttributes(&ObjectAttributes,
                               EventName,
                               OBJ_OPENIF | OBJ_CASE_INSENSITIVE |
                                   OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);

    return ZwCreateEvent(EventHandle,
                         EVENT_ALL_ACCESS,
                         &ObjectAttributes,
                         ManualReset ? NotificationEvent
                                     : SynchronizationEvent,
                         TRUE);
}

VOID
IopSetEvent(
    _In_ PVOID EventPointer)
{
    KeSetEvent((PKEVENT)EventPointer, IO_NO_INCREMENT, FALSE);
}

static
PKEVENT
IopResolveNamedEvent(
    _In_ PUNICODE_STRING EventName,
    _Out_ PHANDLE EventHandle,
    _In_ BOOLEAN ManualReset)
{
    PVOID Named = NULL;
    HANDLE Handle;

    PAGED_CODE();

    if (!NT_SUCCESS(IopCreateEvent(EventName, &Handle, ManualReset))) return NULL;

    /* The handle the driver gets keeps the event alive, so the driver has no reference to give back */
    if (NT_SUCCESS(ObReferenceObjectByHandle(Handle, 0, ExEventObjectType, KernelMode, &Named, NULL)))
    {
        *EventHandle = Handle;
        ObDereferenceObject(Named);
    }
    else
    {
        ZwClose(Handle);
        Named = NULL;
    }

    return Named;
}

/* PUBLIC FUNCTIONS ***********************************************************/

PKEVENT
NTAPI
IoCreateNotificationEvent(
    _In_ PUNICODE_STRING EventName,
    _Out_ PHANDLE EventHandle)
{
    return IopResolveNamedEvent(EventName, EventHandle, TRUE);
}

PKEVENT
NTAPI
IoCreateSynchronizationEvent(
    _In_ PUNICODE_STRING EventName,
    _Out_ PHANDLE EventHandle)
{
    return IopResolveNamedEvent(EventName, EventHandle, FALSE);
}
