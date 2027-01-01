/*
 * PROJECT:     LiberNT Win32k subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Input sinks that composition visuals hand their input to
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <win32k.h>

#define INPUTSINK_TARGET_NONE      0
#define INPUTSINK_TARGET_DEFAULT   1
#define INPUTSINK_TARGET_WINDOW    2

#define INPUTSINK_ACCESS (READ_CONTROL | 0x3)

extern DECLSPEC_IMPORT POBJECT_TYPE ExCompositionObjectType;

typedef struct _INPUTSINK
{
    COMPOSITION_OBJECT_KIND Kind;
    COMPOSITION_INPUT_TARGET Targets[COMPOSITION_INPUT_KINDS];
} INPUTSINK, *PINPUTSINK;

C_ASSERT(FIELD_OFFSET(INPUTSINK, Kind) == 0);
C_ASSERT(FIELD_OFFSET(COMPOSITION_INPUT_SINK_DESC, Targets) == 8);

static NTSTATUS
InputSinkCheckTarget(const COMPOSITION_INPUT_TARGET *Target)
{
    PWND Window;

    switch (Target->Type)
    {
        case INPUTSINK_TARGET_NONE:
        case INPUTSINK_TARGET_DEFAULT:
            return STATUS_SUCCESS;
        case INPUTSINK_TARGET_WINDOW:
            Window = ValidateHwndNoErr((HWND)(ULONG_PTR)Target->Window);
            if (!Window || Window->head.pti->ppi != PsGetCurrentProcessWin32Process())
                return STATUS_INVALID_PARAMETER;
            return STATUS_SUCCESS;
        default:
            return STATUS_INVALID_PARAMETER;
    }
}

NTSTATUS
CompositionObjectReference(
    _In_ HANDLE Handle,
    _In_ ACCESS_MASK Access,
    _In_ COMPOSITION_OBJECT_KIND Kind,
    _Out_ PVOID *Object)
{
    NTSTATUS Status;
    PVOID Found;

    PAGED_CODE();

    *Object = NULL;
    Status = ObReferenceObjectByHandle(Handle, Access, ExCompositionObjectType, UserMode, &Found, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    if (*(const COMPOSITION_OBJECT_KIND *)Found != Kind)
    {
        ObDereferenceObject(Found);
        return STATUS_OBJECT_TYPE_MISMATCH;
    }
    *Object = Found;
    return STATUS_SUCCESS;
}

NTSTATUS
InputSinkReference(
    _In_ HANDLE SinkHandle,
    _Out_ PVOID *Sink)
{
    return CompositionObjectReference(SinkHandle, 0, CompositionObjectInputSink, Sink);
}

/* TODO: what the other targets are for. Only the first one gets mouse input. */
HWND
InputSinkGetMouseWindow(
    _In_ PVOID Object)
{
    const COMPOSITION_INPUT_TARGET *Target = &((const INPUTSINK *)Object)->Targets[0];

    return Target->Type == INPUTSINK_TARGET_WINDOW ? (HWND)(ULONG_PTR)Target->Window : NULL;
}

NTSTATUS
APIENTRY
NtCreateCompositionInputSink(
    _In_ const COMPOSITION_INPUT_SINK_DESC *Desc,
    _Out_ HANDLE *SinkHandle)
{
    COMPOSITION_INPUT_SINK_DESC Captured = { 0 };
    OBJECT_ATTRIBUTES ObjectAttributes;
    NTSTATUS Status = STATUS_SUCCESS;
    HANDLE Handle;
    PINPUTSINK Sink;
    ULONG Size;
    UINT Index;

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

    UserEnterShared();
    for (Index = 0; Index < COMPOSITION_INPUT_KINDS && NT_SUCCESS(Status); ++Index)
        Status = InputSinkCheckTarget(&Captured.Targets[Index]);
    UserLeave();
    if (!NT_SUCCESS(Status))
        return Status;

    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    Status = ObCreateObject(KernelMode, ExCompositionObjectType, &ObjectAttributes, UserMode, NULL,
                            sizeof(*Sink), 0, 0, (PVOID *)&Sink);
    if (!NT_SUCCESS(Status))
        return Status;
    Sink->Kind = CompositionObjectInputSink;
    RtlCopyMemory(Sink->Targets, Captured.Targets, sizeof(Sink->Targets));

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

/* Windows 11 closes a handle of any type here */
NTSTATUS
APIENTRY
NtCloseCompositionInputSink(
    _In_ HANDLE SinkHandle)
{
    return ObCloseHandle(SinkHandle, UserMode);
}

/* EOF */
