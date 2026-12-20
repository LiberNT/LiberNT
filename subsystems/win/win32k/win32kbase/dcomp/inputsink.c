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

typedef struct _INPUTSINK
{
    COMPOSITION_INPUT_TARGET Targets[COMPOSITION_INPUT_KINDS];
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
    PAGED_CODE();
    return ObCloseHandle(SinkHandle, UserMode);
}

/* EOF */
