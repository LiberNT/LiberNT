/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Input sinks that composition visuals hand their input to
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "../w32kbasep.h"
#include <pseh/pseh2.h>

#define INPUTSINK_TARGET_NONE      0
#define INPUTSINK_TARGET_DEFAULT   1
#define INPUTSINK_TARGET_WINDOW    2

#define INPUTSINK_ACCESS (READ_CONTROL | 0x3)

#define COMPOSITION_INPUT_KINDS 5

extern DECLSPEC_IMPORT POBJECT_TYPE ExCompositionObjectType;

/* Layout seen on Windows 11, the names are private */
typedef struct _COMPOSITION_INPUT_TARGET
{
    ULONG Type;
    ULONG Reserved0;
    ULONGLONG Window;
    ULONGLONG Reserved1[5];
} COMPOSITION_INPUT_TARGET;

C_ASSERT(sizeof(COMPOSITION_INPUT_TARGET) == 56);

typedef struct _COMPOSITION_INPUT_SINK_DESC
{
    ULONG Size;
    ULONG Reserved;
    COMPOSITION_INPUT_TARGET Targets[COMPOSITION_INPUT_KINDS];
    ULONGLONG Reserved1;
} COMPOSITION_INPUT_SINK_DESC;

/* The short form ends before the fifth target */
#define COMPOSITION_INPUT_SINK_DESC_SIZE1 \
    (FIELD_OFFSET(COMPOSITION_INPUT_SINK_DESC, Targets) + 4 * sizeof(COMPOSITION_INPUT_TARGET))

C_ASSERT(COMPOSITION_INPUT_SINK_DESC_SIZE1 == 0xe8);
C_ASSERT(sizeof(COMPOSITION_INPUT_SINK_DESC) == 0x128);
C_ASSERT(FIELD_OFFSET(COMPOSITION_INPUT_SINK_DESC, Targets) == 8);

#define INPUTSINK_SIGNATURE 'kniS'

typedef struct _INPUTSINK
{
    COMPOSITION_INPUT_TARGET Targets[COMPOSITION_INPUT_KINDS];
    ULONG Signature;
    BOOLEAN Implicit;
    LUID Luid;
} INPUTSINK, *PINPUTSINK;

static NTSTATUS
InputSinkCheckTarget(const COMPOSITION_INPUT_TARGET *Target)
{
    PW32K_USER_OBJECT Window;
    PW32K_THREAD Owner;
    HWND Handle;

    ASSERT(W32kIsUserLocked());

    switch (Target->Type)
    {
        case INPUTSINK_TARGET_NONE:
        case INPUTSINK_TARGET_DEFAULT:
            return STATUS_SUCCESS;
        case INPUTSINK_TARGET_WINDOW:
            if (Target->Window == 0 || Target->Window > (ULONGLONG)MAXULONG_PTR)
                return STATUS_INVALID_PARAMETER;
            Handle = (HWND)(ULONG_PTR)Target->Window;
            Window = W32kValidateUserHandle(Handle, W32kUserWindow);
            Owner = Window != NULL ? Window->Owner : NULL;
            if (Owner == NULL || Owner->Process != W32kGetCurrentProcess() ||
                W32kFullCallbacks.TopLevelWindow(Handle) == NULL)
            {
                return STATUS_INVALID_PARAMETER;
            }
            return STATUS_SUCCESS;
        default:
            return STATUS_INVALID_PARAMETER;
    }
}

NTSTATUS
W32kReferenceInputSink(
    _In_ HANDLE SinkHandle,
    _Outptr_ PVOID *Sink)
{
    PAGED_CODE();
    return ObReferenceObjectByHandle(SinkHandle, 0, ExCompositionObjectType, UserMode, Sink, NULL);
}

/* TODO: what the other targets are for. Only the first one gets mouse input. */
HWND
W32kInputSinkMouseWindow(
    _In_ PVOID Object)
{
    const COMPOSITION_INPUT_TARGET *Target = &((const INPUTSINK *)Object)->Targets[0];

    return Target->Type == INPUTSINK_TARGET_WINDOW ? (HWND)(ULONG_PTR)Target->Window : NULL;
}

VOID
W32kInputSinkLuid(
    _In_ PVOID Object,
    _Out_ PLUID Luid)
{
    *Luid = ((const INPUTSINK *)Object)->Luid;
}

static
NTSTATUS
W32kCreateInputSink(
    _In_ const COMPOSITION_INPUT_SINK_DESC *Desc,
    _Out_ HANDLE *SinkHandle,
    _In_ BOOLEAN Implicit)
{
    COMPOSITION_INPUT_SINK_DESC Captured = { 0 };
    OBJECT_ATTRIBUTES ObjectAttributes;
    NTSTATUS Status = STATUS_SUCCESS;
    HANDLE Handle;
    PINPUTSINK Sink;
    ULONG Size;
    UINT Index;

    PAGED_CODE();

    if (!Desc || !SinkHandle)
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        ProbeForWrite(SinkHandle, sizeof(*SinkHandle), sizeof(*SinkHandle));
        ProbeForRead(Desc, sizeof(*Desc), sizeof(ULONG));
        Size = *(volatile const ULONG *)&Desc->Size >= sizeof(*Desc) ? sizeof(*Desc) : COMPOSITION_INPUT_SINK_DESC_SIZE1;
        RtlCopyMemory(&Captured, Desc, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;

    W32kEnterUserShared();
    for (Index = 0; Index < COMPOSITION_INPUT_KINDS && NT_SUCCESS(Status); ++Index)
        Status = InputSinkCheckTarget(&Captured.Targets[Index]);
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
        return Status;

    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    Status = ObCreateObject(KernelMode, ExCompositionObjectType, &ObjectAttributes, UserMode, NULL,
                            sizeof(*Sink), 0, 0, (PVOID *)&Sink);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlCopyMemory(Sink->Targets, Captured.Targets, sizeof(Sink->Targets));
    Sink->Signature = INPUTSINK_SIGNATURE;
    Sink->Implicit = Implicit;
    /* FIXME: how Windows numbers its sinks is not measured; each gets a locally unique id */
    Status = ZwAllocateLocallyUniqueId(&Sink->Luid);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Sink);
        return Status;
    }

    Status = ObInsertObject(Sink, NULL, INPUTSINK_ACCESS, 0, NULL, &Handle);
    if (!NT_SUCCESS(Status))
        return Status;

    _SEH2_TRY
    {
        *SinkHandle = Handle;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        ObCloseHandle(Handle, UserMode);
    return Status;
}

NTSTATUS
APIENTRY
NtCreateCompositionInputSink(
    _In_ const COMPOSITION_INPUT_SINK_DESC *Desc,
    _Out_ HANDLE *SinkHandle)
{
    PAGED_CODE();
    return W32kCreateInputSink(Desc, SinkHandle, FALSE);
}

/* FIXME: what an implicit sink changes besides the query that reports it is not measured */
NTSTATUS
APIENTRY
NtCreateImplicitCompositionInputSink(
    _In_ const COMPOSITION_INPUT_SINK_DESC *Desc,
    _Out_ HANDLE *SinkHandle)
{
    PAGED_CODE();
    return W32kCreateInputSink(Desc, SinkHandle, TRUE);
}

/* A composition object handle that names an input sink */
static
NTSTATUS
W32kReferenceSinkObject(
    _In_ HANDLE SinkHandle,
    _Outptr_ PINPUTSINK *Sink)
{
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kReferenceInputSink(SinkHandle, (PVOID *)Sink);
    if (!NT_SUCCESS(Status))
        return Status;
    if ((*Sink)->Signature != INPUTSINK_SIGNATURE)
    {
        ObDereferenceObject(*Sink);
        *Sink = NULL;
        return STATUS_OBJECT_TYPE_MISMATCH;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
APIENTRY
NtQueryCompositionInputIsImplicit(
    _In_ HANDLE SinkHandle,
    _Out_ BOOL *UserImplicit)
{
    PINPUTSINK Sink;
    BOOL Implicit;
    NTSTATUS Status;

    PAGED_CODE();

    if (UserImplicit == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = W32kReferenceSinkObject(SinkHandle, &Sink);
    if (!NT_SUCCESS(Status))
        return Status;
    Implicit = Sink->Implicit;
    ObDereferenceObject(Sink);
    _SEH2_TRY
    {
        ProbeForWrite(UserImplicit, sizeof(*UserImplicit), sizeof(ULONG));
        *UserImplicit = Implicit;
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
NtQueryCompositionInputSinkLuid(
    _In_ HANDLE SinkHandle,
    _Out_ PLUID UserLuid)
{
    PINPUTSINK Sink;
    NTSTATUS Status;
    LUID Luid;

    PAGED_CODE();

    if (UserLuid == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = W32kReferenceSinkObject(SinkHandle, &Sink);
    if (!NT_SUCCESS(Status))
        return Status;
    Luid = Sink->Luid;
    ObDereferenceObject(Sink);
    _SEH2_TRY
    {
        ProbeForWrite(UserLuid, sizeof(*UserLuid), sizeof(ULONG));
        *UserLuid = Luid;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* TODO: the core application view a sink belongs to (the width of its id is not measured); no view exists, so every sink reports view 0 */
NTSTATUS
APIENTRY
NtQueryCompositionInputSinkViewId(
    _In_ HANDLE SinkHandle,
    _Out_ PULONGLONG UserViewId)
{
    PINPUTSINK Sink;
    NTSTATUS Status;

    PAGED_CODE();

    if (UserViewId == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = W32kReferenceSinkObject(SinkHandle, &Sink);
    if (!NT_SUCCESS(Status))
        return Status;
    ObDereferenceObject(Sink);
    _SEH2_TRY
    {
        ProbeForWrite(UserViewId, sizeof(*UserViewId), sizeof(ULONG));
        *UserViewId = 0;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* FIXME: the sink is reported in the description it was made from, in the size the caller's Size field gives */
NTSTATUS
APIENTRY
NtQueryCompositionInputSink(
    _In_ HANDLE SinkHandle,
    _Inout_ COMPOSITION_INPUT_SINK_DESC *UserDesc)
{
    COMPOSITION_INPUT_TARGET Targets[COMPOSITION_INPUT_KINDS];
    PINPUTSINK Sink;
    ULONG Size;
    ULONG Count;
    NTSTATUS Status;

    PAGED_CODE();

    if (UserDesc == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = W32kReferenceSinkObject(SinkHandle, &Sink);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlCopyMemory(Targets, Sink->Targets, sizeof(Targets));
    ObDereferenceObject(Sink);
    _SEH2_TRY
    {
        ProbeForWrite(UserDesc, COMPOSITION_INPUT_SINK_DESC_SIZE1, sizeof(ULONG));
        Size = *(volatile const ULONG *)&UserDesc->Size;
        Count = (Size >= sizeof(*UserDesc)) ? COMPOSITION_INPUT_KINDS : COMPOSITION_INPUT_KINDS - 1;
        if (Count == COMPOSITION_INPUT_KINDS)
            ProbeForWrite(UserDesc, sizeof(*UserDesc), sizeof(ULONG));
        RtlCopyMemory(UserDesc->Targets, Targets, Count * sizeof(Targets[0]));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* FIXME: the process and the access the new handle gets are not measured: the caller's, with the access a sink is made with */
NTSTATUS
APIENTRY
NtDuplicateCompositionInputSink(
    _In_ HANDLE SinkHandle,
    _Out_ HANDLE *UserNewHandle)
{
    PINPUTSINK Sink;
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();

    if (UserNewHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = W32kReferenceSinkObject(SinkHandle, &Sink);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ObOpenObjectByPointer(Sink, 0, NULL, INPUTSINK_ACCESS, ExCompositionObjectType, UserMode, &Handle);
    ObDereferenceObject(Sink);
    if (!NT_SUCCESS(Status))
        return Status;
    _SEH2_TRY
    {
        ProbeForWrite(UserNewHandle, sizeof(*UserNewHandle), sizeof(ULONG));
        *UserNewHandle = Handle;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        ObCloseHandle(Handle, UserMode);
    return Status;
}

/* Windows 11 closes a handle of any type here */
NTSTATUS
APIENTRY
NtCloseCompositionInputSink(
    _In_ HANDLE SinkHandle)
{
    PAGED_CODE();
    return ObCloseHandle(SinkHandle, UserMode);
}

/* EOF */
