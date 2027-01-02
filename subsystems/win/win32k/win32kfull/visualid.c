/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Visual identifiers: the locally unique names windows are given as visuals, and points mapped between them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

/* FIXME: the visual point layout is not measured; a POINT stands in */
typedef POINT W32K_VISUAL_POINT;

#define W32K_MAX_VISUAL_POINTS 0x1000

typedef struct _W32K_VISUAL_ID_SESSION
{
    LIST_ENTRY Windows;
} W32K_VISUAL_ID_SESSION;

static
VOID
NTAPI
W32kInitializeVisualIdSession(
    _Inout_ PVOID Part)
{
    W32K_VISUAL_ID_SESSION *Session = Part;

    InitializeListHead(&Session->Windows);
}

W32K_DEFINE_SESSION_PART(W32kVisualIdSession, W32K_VISUAL_ID_SESSION, W32kInitializeVisualIdSession);

#define W32kVisualIdSessionOf() W32K_FULL_SESSION(W32kVisualIdSession, W32K_VISUAL_ID_SESSION)

VOID
W32kForgetVisualIdentifier(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (!Window->HasVisualId)
        return;
    RemoveEntryList(&Window->VisualIdLink);
    Window->HasVisualId = FALSE;
    RtlZeroMemory(&Window->VisualId, sizeof(Window->VisualId));
}

static
PW32K_WINDOW
W32kWindowOfVisualIdentifier(
    _In_ const LUID *Id)
{
    W32K_VISUAL_ID_SESSION *Session = W32kVisualIdSessionOf();
    PW32K_WINDOW Window;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    for (Entry = Session->Windows.Flink; Entry != &Session->Windows; Entry = Entry->Flink)
    {
        Window = CONTAINING_RECORD(Entry, W32K_WINDOW, VisualIdLink);
        ASSERT(Window->HasVisualId);
        if (Window->VisualId.LowPart == Id->LowPart && Window->VisualId.HighPart == Id->HighPart)
            return Window;
    }
    return NULL;
}

static
NTSTATUS
W32kCaptureLuid(
    _In_ const LUID *UserLuid,
    _Out_ PLUID Luid)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForRead(UserLuid, sizeof(*UserLuid), sizeof(ULONG));
        *Luid = *UserLuid;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* FIXME: the argument order is not measured: the window and its identifier stand in; a window has one identifier */
BOOL
APIENTRY
NtUserAddVisualIdentifier(
    _In_ HWND Handle,
    _In_ const LUID *UserId)
{
    PW32K_WINDOW Window;
    NTSTATUS Status;
    LUID Id;

    PAGED_CODE();

    Status = W32kCaptureLuid(UserId, &Id);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (W32kWindowOfVisualIdentifier(&Id) != NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ALREADY_EXISTS);
        return FALSE;
    }
    W32kForgetVisualIdentifier(Window);
    Window->VisualId = Id;
    Window->HasVisualId = TRUE;
    InsertTailList(&W32kVisualIdSessionOf()->Windows, &Window->VisualIdLink);
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserRemoveVisualIdentifier(
    _In_ const LUID *UserId)
{
    PW32K_WINDOW Window;
    NTSTATUS Status;
    LUID Id;

    PAGED_CODE();

    Status = W32kCaptureLuid(UserId, &Id);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Window = W32kWindowOfVisualIdentifier(&Id);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_NOT_FOUND);
        return FALSE;
    }
    if (Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kForgetVisualIdentifier(Window);
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: visuals have no transform of their own yet; a point moves from one window's client area to the other's */
BOOL
APIENTRY
NtUserMapPointsByVisualIdentifier(
    _In_ const LUID *UserFrom,
    _In_ const LUID *UserTo,
    _In_ ULONG Count,
    _In_reads_(Count) const W32K_VISUAL_POINT *Input,
    _Out_writes_(Count) W32K_VISUAL_POINT *Output)
{
    PW32K_WINDOW From, To;
    POINT FromOrigin = {0, 0}, ToOrigin = {0, 0};
    W32K_VISUAL_POINT Point;
    NTSTATUS Status;
    LUID FromId, ToId;
    ULONG Index;

    PAGED_CODE();

    if (Count == 0 || Count > W32K_MAX_VISUAL_POINTS)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Status = W32kCaptureLuid(UserFrom, &FromId);
    if (NT_SUCCESS(Status))
        Status = W32kCaptureLuid(UserTo, &ToId);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    W32kEnterUserShared();
    From = W32kWindowOfVisualIdentifier(&FromId);
    To = W32kWindowOfVisualIdentifier(&ToId);
    if (From == NULL || To == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_NOT_FOUND);
        return FALSE;
    }
    W32kClientToScreenPoint(From, &FromOrigin);
    W32kClientToScreenPoint(To, &ToOrigin);
    W32kLeaveUser();

    _SEH2_TRY
    {
        ProbeForRead(Input, Count * sizeof(*Input), sizeof(ULONG));
        ProbeForWrite(Output, Count * sizeof(*Output), sizeof(ULONG));
        for (Index = 0; Index < Count; Index++)
        {
            Point = Input[Index];
            Point.x += FromOrigin.x - ToOrigin.x;
            Point.y += FromOrigin.y - ToOrigin.y;
            Output[Index] = Point;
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
    return TRUE;
}
