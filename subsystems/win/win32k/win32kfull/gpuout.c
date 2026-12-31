/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The display outputs the compositor flips its swap chains to
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "composep.h"

static
VOID
W32kLockGpuOutputs(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&State->OutputLock, 0);
    ASSERT(State->OutputLockOwner == NULL);
    State->OutputLockOwner = KeGetCurrentThread();
}

static
VOID
W32kUnlockGpuOutputs(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    ASSERT(State->OutputLockOwner == KeGetCurrentThread());

    State->OutputLockOwner = NULL;
    ExReleasePushLockExclusiveEx(&State->OutputLock, 0);
    KeLeaveCriticalRegion();
}

static
NTSTATUS
W32kReleaseGpuOutputOwner(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_GPU_OUTPUT Output)
{
    PW32K_GPU_OUTPUT_OWNER Owner = &Output->Owner;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(State->OutputLockOwner == KeGetCurrentThread());
    ASSERT(!W32kIsUserLocked());
    ASSERT(Output->Window == 0);

    if (Owner->Generation == 0)
        return STATUS_SUCCESS;
    Status = W32kSetCompositorSourceOwner(&Owner->AdapterLuid, Owner->VidPnSourceId, Owner->ProcessId, Owner->Window,
                                          Owner->Generation, 0, 0, FALSE);
    if (Status == STATUS_NOT_FOUND)
        Status = STATUS_SUCCESS;
    if (NT_SUCCESS(Status))
        RtlZeroMemory(Owner, sizeof(*Owner));
    return Status;
}

static
BOOLEAN
W32kIsCompositorWindow(
    _In_ PW32K_COMPOSE_SESSION State,
    _In_ ULONG_PTR Handle)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    Window = W32kValidateWindow((HWND)Handle);
    return Window != NULL && Window->Thread != NULL && Window->Thread->Process->Process == State->Compositor;
}

static
NTSTATUS
W32kUnregisterGpuOutput(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_GPU_OUTPUT Output)
{
    BOOLEAN Compositor;

    PAGED_CODE();
    ASSERT(State->OutputLockOwner == KeGetCurrentThread());

    W32kEnterUserShared();
    Compositor = State->Compositor == PsGetCurrentProcess();
    W32kLeaveUser();
    if (!Compositor)
        return STATUS_ACCESS_DENIED;

    W32kFlipSetOutput(State, (ULONG)(Output - State->Outputs), NULL);
    Output->Window = 0;
    Output->Width = 0;
    Output->Height = 0;
    Output->Turn = DMDO_DEFAULT;
    return W32kReleaseGpuOutputOwner(State, Output);
}

static
NTSTATUS
W32kRegisterGpuOutput(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_GPU_OUTPUT Output,
    _In_ const DWM_GPU_OUTPUT *Request)
{
    W32K_GPU_OUTPUT_OWNER Owner;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Live = FALSE;
    ULONG Turn;

    PAGED_CODE();
    ASSERT(State->OutputLockOwner == KeGetCurrentThread());
    ASSERT(Request->Window != 0);
    ASSERT(Output->Window == 0 || Output->Owner.Generation != 0);

    W32kEnterUserShared();
    if (State->Compositor != PsGetCurrentProcess() || !W32kIsCompositorWindow(State, (ULONG_PTR)Request->Window))
        Status = STATUS_ACCESS_DENIED;
    else if (Output->Window != 0)
        Live = Output->Owner.ProcessId == PsGetCurrentProcessId() && W32kIsCompositorWindow(State, Output->Window);
    Turn = W32kGetDisplayTurnLocked(Request->Device);
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
        return Status;

    if (Live)
    {
        if (Output->Window == (ULONG_PTR)Request->Window && Output->Width == Request->Width &&
            Output->Height == Request->Height && Output->Turn == Turn)
        {
            return STATUS_SUCCESS;
        }
        return STATUS_DEVICE_BUSY;
    }

    /* FIXME: the source of an output whose window was destroyed stays claimed until the compositor registers that output again or exits */
    W32kFlipSetOutput(State, (ULONG)(Output - State->Outputs), NULL);
    Output->Window = 0;
    Output->Width = 0;
    Output->Height = 0;
    Output->Turn = DMDO_DEFAULT;
    Status = W32kReleaseGpuOutputOwner(State, Output);
    if (!NT_SUCCESS(Status))
        return Status;
    if (State->NextOutputGeneration == MAXULONGLONG)
        return STATUS_INTEGER_OVERFLOW;

    RtlZeroMemory(&Owner, sizeof(Owner));
    Status = W32kQueryDisplaySource(Request->Device, &Owner.AdapterLuid, &Owner.VidPnSourceId);
    if (!NT_SUCCESS(Status))
        return Status;
    Owner.ProcessId = PsGetCurrentProcessId();
    Owner.Window = (ULONG_PTR)Request->Window;
    Owner.Generation = ++State->NextOutputGeneration;
    Status = W32kSetCompositorSourceOwner(&Owner.AdapterLuid, Owner.VidPnSourceId, Owner.ProcessId, Owner.Window,
                                          Owner.Generation, Request->Width, Request->Height, TRUE);
    if (!NT_SUCCESS(Status))
        return Status;

    Output->Owner = Owner;
    Output->Window = Owner.Window;
    Output->Width = Request->Width;
    Output->Height = Request->Height;
    Output->Turn = Turn;
    W32kFlipSetOutput(State, (ULONG)(Output - State->Outputs), Output);
    return STATUS_SUCCESS;
}

VOID
W32kReleaseGpuOutputs(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    HANDLE ProcessId = PsGetCurrentProcessId();
    PW32K_GPU_OUTPUT Output;
    ULONG Index;

    PAGED_CODE();

    W32kLockGpuOutputs(State);
    for (Index = 0; Index < DWM_MAX_GPU_OUTPUTS; Index++)
    {
        Output = &State->Outputs[Index];
        ASSERT(Output->Window == 0 || Output->Owner.Generation != 0);
        if (Output->Owner.Generation == 0 || Output->Owner.ProcessId != ProcessId)
            continue;
        W32kFlipSetOutput(State, Index, NULL);
        Output->Window = 0;
        Output->Width = 0;
        Output->Height = 0;
        Output->Turn = DMDO_DEFAULT;
        /* FIXME: a source the graphics kernel refuses to release stays claimed until the compositor exits */
        (VOID)W32kReleaseGpuOutputOwner(State, Output);
    }
    W32kUnlockGpuOutputs(State);
}

NTSTATUS
W32kDwmSetGpuOutputRequest(
    _In_ PVOID User)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_GPU_OUTPUT Output;
    DWM_GPU_OUTPUT Request;
    NTSTATUS Status;
    ULONG Length;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForRead(User, sizeof(Request), sizeof(ULONG));
        Request = *(volatile DWM_GPU_OUTPUT *)User;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Request.StructSize != sizeof(Request))
        return STATUS_INFO_LENGTH_MISMATCH;
    if (Request.Output >= DWM_MAX_GPU_OUTPUTS)
        return STATUS_INVALID_PARAMETER;
    if (Request.Window != 0)
    {
        Length = 0;
        while (Length < ARRAYSIZE(Request.Device) && Request.Device[Length] != UNICODE_NULL)
            Length++;
        if (Request.Window > (ULONGLONG)MAXULONG_PTR || Request.Width == 0 || Request.Height == 0 ||
            Request.Width > MAXLONG || Request.Height > MAXLONG || Length == 0 || Length == ARRAYSIZE(Request.Device))
        {
            return STATUS_INVALID_PARAMETER;
        }
    }

    Output = &State->Outputs[Request.Output];
    W32kLockGpuOutputs(State);
    if (Request.Window == 0)
        Status = W32kUnregisterGpuOutput(State, Output);
    else
        Status = W32kRegisterGpuOutput(State, Output, &Request);
    ASSERT(Output->Window == 0 || Output->Owner.Generation != 0);
    W32kUnlockGpuOutputs(State);
    return Status;
}

BOOLEAN
NTAPI
W32kGpuOutputPresent(
    _Inout_ HWND *Window,
    _In_ const RECT *Source,
    _In_ const RECT *Destination,
    _Out_ PULONG VidPnSourceId)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    const W32K_GPU_OUTPUT *Output;
    PW32K_WINDOW Target;
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    *VidPnSourceId = 0;
    if (State->Compositor != PsGetCurrentProcess())
        return FALSE;
    for (Index = 0; Index < DWM_MAX_GPU_OUTPUTS; Index++)
    {
        Output = &State->Flip.Outputs[Index];
        if (*Window == NULL || Output->Window == (ULONG_PTR)*Window)
            break;
    }
    if (Index == DWM_MAX_GPU_OUTPUTS || Output->Window == 0)
        return FALSE;
    Target = W32kValidateWindow((HWND)Output->Window);
    if (Target == NULL)
        return FALSE;
    ASSERT(Output->Width != 0);
    ASSERT(Output->Height != 0);
    if (Source->left != 0 || Source->top != 0 || Source->right != (LONG)Output->Width || Source->bottom != (LONG)Output->Height ||
        Destination->left != Target->WindowRect.left || Destination->top != Target->WindowRect.top ||
        Destination->right - Destination->left != (LONG)Output->Width || Destination->bottom - Destination->top != (LONG)Output->Height)
    {
        return FALSE;
    }
    *Window = (HWND)Output->Window;
    *VidPnSourceId = Output->Owner.VidPnSourceId;
    return TRUE;
}
