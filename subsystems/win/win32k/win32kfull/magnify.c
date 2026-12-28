/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Magnifier lens contexts, mirror rendering and the magnifier offsets the compositor reports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_TAG_MAG 'gM3W'

/* FIXME: the context information classes and their sizes are not measured; a class keeps up to this many bytes */
#define W32K_MAG_CONTEXT_MAX 0x400

typedef struct _W32K_MAG_CONTEXT
{
    struct _W32K_MAG_CONTEXT *Next;
    DWORD InfoClass;
    ULONG Size;
    UCHAR Data[ANYSIZE_ARRAY];
} W32K_MAG_CONTEXT, *PW32K_MAG_CONTEXT;

typedef struct _W32K_MAG_SESSION
{
    POINT FullscreenOffset;
    BOOL FullscreenOffsetValid;
    DWORD DesktopMagnifierState;
} W32K_MAG_SESSION, *PW32K_MAG_SESSION;

W32K_DEFINE_SESSION_PART(W32kMagSession, W32K_MAG_SESSION, NULL);

#define W32kMagSessionOf() W32K_FULL_SESSION(W32kMagSession, W32K_MAG_SESSION)

VOID
W32kFreeMagContexts(
    _Inout_ PW32K_WINDOW Window)
{
    PW32K_MAG_CONTEXT Context;

    ASSERT(W32kIsUserLockedExclusive());

    while (Window->MagContexts != NULL)
    {
        Context = Window->MagContexts;
        Window->MagContexts = Context->Next;
        ExFreePoolWithTag(Context, W32K_TAG_MAG);
    }
}

static
PW32K_MAG_CONTEXT *
W32kFindMagContext(
    _In_ PW32K_WINDOW Window,
    _In_ DWORD InfoClass)
{
    PW32K_MAG_CONTEXT *Link;

    ASSERT(W32kIsUserLocked());

    for (Link = &Window->MagContexts; *Link != NULL; Link = &(*Link)->Next)
    {
        if ((*Link)->InfoClass == InfoClass)
            return Link;
    }
    return NULL;
}

/* TODO: the lens a magnifier window draws; its context is kept on the window and handed back */
BOOL
APIENTRY
NtUserMagSetContextInformation(
    _In_ HWND Handle,
    _In_ DWORD InfoClass,
    _In_reads_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size)
{
    PW32K_MAG_CONTEXT Context;
    PW32K_MAG_CONTEXT *Link;
    PW32K_WINDOW Window;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (Size == 0 || Size > W32K_MAG_CONTEXT_MAX || Buffer == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Context = ExAllocatePoolZero(PagedPool, FIELD_OFFSET(W32K_MAG_CONTEXT, Data) + Size, W32K_TAG_MAG);
    if (Context == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Context->InfoClass = InfoClass;
    Context->Size = Size;
    _SEH2_TRY
    {
        ProbeForRead(Buffer, Size, sizeof(UCHAR));
        RtlCopyMemory(Context->Data, Buffer, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Context, W32K_TAG_MAG);
        W32kSetLastNtError(Status);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        ExFreePoolWithTag(Context, W32K_TAG_MAG);
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess())
    {
        W32kLeaveUser();
        ExFreePoolWithTag(Context, W32K_TAG_MAG);
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Link = W32kFindMagContext(Window, InfoClass);
    if (Link != NULL)
    {
        PW32K_MAG_CONTEXT Previous = *Link;

        Context->Next = Previous->Next;
        *Link = Context;
        W32kLeaveUser();
        ExFreePoolWithTag(Previous, W32K_TAG_MAG);
        return TRUE;
    }
    Context->Next = Window->MagContexts;
    Window->MagContexts = Context;
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: a class the window was never given is reported as not found, which is not measured */
BOOL
APIENTRY
NtUserMagGetContextInformation(
    _In_ HWND Handle,
    _In_ DWORD InfoClass,
    _Out_writes_bytes_opt_(*Size) PVOID Buffer,
    _Inout_ PULONG Size)
{
    UCHAR Data[W32K_MAG_CONTEXT_MAX];
    PW32K_MAG_CONTEXT *Link;
    PW32K_WINDOW Window;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Capacity = 0;
    ULONG Stored;

    PAGED_CODE();

    if (Size == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForWrite(Size, sizeof(*Size), sizeof(ULONG));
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
        return FALSE;
    }

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Link = W32kFindMagContext(Window, InfoClass);
    if (Link == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_NOT_FOUND);
        return FALSE;
    }
    Stored = (*Link)->Size;
    ASSERT(Stored != 0);
    ASSERT(Stored <= sizeof(Data));
    RtlCopyMemory(Data, (*Link)->Data, Stored);
    W32kLeaveUser();

    _SEH2_TRY
    {
        *Size = Stored;
        if (Buffer != NULL && Capacity >= Stored)
        {
            ProbeForWrite(Buffer, Stored, sizeof(UCHAR));
            RtlCopyMemory(Buffer, Data, Stored);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    if (Buffer == NULL || Capacity < Stored)
    {
        W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    return TRUE;
}

/* FIXME: the control codes are not measured; every code is refused */
BOOL
APIENTRY
NtUserMagControl(
    _In_ DWORD Control,
    _In_opt_ PVOID Argument)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Control);
    UNREFERENCED_PARAMETER(Argument);
    W32kSetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

/* TODO: drawing a window mirrored for the magnifier; the request is only kept on the window */
BOOL
APIENTRY
NtUserSetMirrorRendering(
    _In_ HWND Handle,
    _In_ DWORD Flags)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Flags != 0)
        Window->BehaviorFlags |= W32K_BEHAVIOR_MIRROR_RENDERING;
    else
        Window->BehaviorFlags &= ~W32K_BEHAVIOR_MIRROR_RENDERING;
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: the arguments are not measured: a validity flag and the offset stand in; only the compositor reports them */
BOOL
APIENTRY
NtUserSetFullscreenMagnifierOffsetsDWMUpdated(
    _In_ BOOL Valid,
    _In_ LONG X,
    _In_ LONG Y)
{
    PW32K_MAG_SESSION Session;

    PAGED_CODE();

    W32kEnterUserExclusive();
    if (!W32kIsCompositorCaller())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Session = W32kMagSessionOf();
    Session->FullscreenOffsetValid = Valid != FALSE;
    Session->FullscreenOffset.x = X;
    Session->FullscreenOffset.y = Y;
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: the argument is not measured; only the compositor reports it, and it is kept */
BOOL
APIENTRY
NtUserSetMagnificationDesktopMagnifierOffsetsDWMUpdated(
    _In_ DWORD State)
{
    PAGED_CODE();

    W32kEnterUserExclusive();
    if (!W32kIsCompositorCaller())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kMagSessionOf()->DesktopMagnifierState = State;
    W32kLeaveUser();
    return TRUE;
}
